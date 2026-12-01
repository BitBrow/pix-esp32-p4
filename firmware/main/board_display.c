#include "board_display.h"

#include <stdint.h>
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_check.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_io.h"
#include "esp_ldo_regulator.h"
#include "hal/axi_icm_ll.h"
#include "hal/dw_gdma_ll.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "board_display";
enum {
    LCD_IO_EN = 1, LCD_VDD_EN = 9, LCD_RESET = 4, BACKLIGHT = 3,
    PANEL_DELAY = 0x100, PWM_MAX = 1023,
    DSI_LANE_MBPS = 840, DPI_CLOCK_MHZ = 60
};

typedef struct {
    uint16_t command;
    uint8_t count;
    uint8_t data[3];
} panel_command_t;

static const panel_command_t init_commands[] = {
#include "ili9881c_2lane.inc"
};

static void wait_ms(unsigned ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms) + 1);
}

static esp_err_t panel_power_on(void)
{
    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE, .timer_num = LEDC_TIMER_0,
        .duty_resolution = LEDC_TIMER_10_BIT, .freq_hz = 20000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), TAG, "backlight timer");
    const ledc_channel_config_t channel = {
        .gpio_num = BACKLIGHT, .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0, .timer_sel = LEDC_TIMER_0, .duty = 0,
    };
    ESP_RETURN_ON_ERROR(ledc_channel_config(&channel), TAG, "backlight channel");

    const gpio_config_t pins = {
        .pin_bit_mask = (1ULL << LCD_IO_EN) | (1ULL << LCD_VDD_EN) |
                        (1ULL << LCD_RESET),
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&pins), TAG, "power control pins");
    ESP_RETURN_ON_ERROR(gpio_set_level(LCD_RESET, 0), TAG, "assert reset");
    ESP_RETURN_ON_ERROR(gpio_set_level(LCD_IO_EN, 1), TAG, "I/O supply");
    wait_ms(10);
    ESP_RETURN_ON_ERROR(gpio_set_level(LCD_VDD_EN, 1), TAG, "LCD supply");
    wait_ms(15);
    ESP_RETURN_ON_ERROR(gpio_set_level(LCD_RESET, 1), TAG, "reset high");
    wait_ms(10);
    ESP_RETURN_ON_ERROR(gpio_set_level(LCD_RESET, 0), TAG, "reset pulse");
    wait_ms(20);
    ESP_RETURN_ON_ERROR(gpio_set_level(LCD_RESET, 1), TAG, "release reset");
    wait_ms(125);

    return ESP_OK;
}

esp_err_t board_display_set_brightness(unsigned percent)
{
    ESP_RETURN_ON_FALSE(percent <= 100, ESP_ERR_INVALID_ARG, TAG, "brightness");
    ESP_RETURN_ON_ERROR(ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0,
                                     PWM_MAX * percent / 100), TAG, "set backlight duty");
    ESP_RETURN_ON_ERROR(ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0), TAG, "apply backlight");
    ESP_LOGI(TAG, "backlight=%u%%", percent);
    return ESP_OK;
}

esp_err_t board_display_prepare(esp_lcd_panel_handle_t *panel)
{
    ESP_RETURN_ON_ERROR(panel_power_on(), TAG, "sequencing panel power");
    esp_ldo_channel_handle_t phy_supply;
    const esp_ldo_channel_config_t ldo = {.chan_id = 3, .voltage_mv = 2500};
    ESP_RETURN_ON_ERROR(esp_ldo_acquire_channel(&ldo, &phy_supply), TAG, "DPHY supply");

    esp_lcd_dsi_bus_handle_t bus;
    /* 840 / (8 * 60) = 7/4 byte clocks per pixel. All horizontal intervals
     * are multiples of four, so the host and bridge agree on all 908 pixels. */
    const esp_lcd_dsi_bus_config_t dsi = {
        .bus_id = 0, .num_data_lanes = 2, .lane_bit_rate_mbps = DSI_LANE_MBPS,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_dsi_bus(&dsi, &bus), TAG, "DSI bus");
    esp_lcd_panel_io_handle_t io;
    const esp_lcd_dbi_io_config_t dbi = {
        .virtual_channel = 0, .lcd_cmd_bits = 8, .lcd_param_bits = 8,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_dbi(bus, &dbi, &io), TAG, "DSI command interface");
    for (size_t i = 0; i < sizeof(init_commands) / sizeof(init_commands[0]); ++i) {
        const panel_command_t *cmd = &init_commands[i];
        if (cmd->command == PANEL_DELAY) {
            wait_ms(cmd->count);
        } else {
            ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(io, cmd->command, cmd->data, cmd->count),
                                TAG, "panel command %02x", cmd->command);
        }
    }
    ESP_LOGI(TAG, "ILI9881C vendor sequence sent; two DSI lanes at %d Mbps each", DSI_LANE_MBPS);
    const esp_lcd_dpi_panel_config_t dpi = {
        .virtual_channel = 0, .dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_PLL_F240M,
        .dpi_clock_freq_mhz = DPI_CLOCK_MHZ, .in_color_format = LCD_COLOR_FMT_RGB888,
        .out_color_format = LCD_COLOR_FMT_RGB888, .num_fbs = PANEL_BUFFERS,
        .video_timing = {
            .h_size = PANEL_WIDTH, .v_size = PANEL_HEIGHT,
            .hsync_pulse_width = 8, .hsync_back_porch = 48, .hsync_front_porch = 52,
            .vsync_pulse_width = 6, .vsync_back_porch = 16, .vsync_front_porch = 15,
        },
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_dpi(bus, &dpi, panel), TAG, "DPI panel");
    // On P4 the display DW-GDMA reads PSRAM on master port 1 (MST2 in ICM).
    // Give its time-critical reads precedence over the DMA2D JPEG/PPA bursts.
    _Static_assert(DW_GDMA_LL_MASTER_PORT_MEMORY == 1, "P4 scanout memory port");
    const unsigned previous = AXI_ICM.mst_arqos_reg0.reg_gdma_mst2_arqos;
    const unsigned write_qos = AXI_ICM.mst_awqos_reg0.reg_gdma_mst2_awqos;
    const unsigned read_qos = previous < 8 ? 8 : previous;
    axi_icm_ll_set_dw_gdma_qos_arbiter_prio(DW_GDMA_LL_MASTER_PORT_MEMORY, write_qos, read_qos);
    ESP_LOGI(TAG, "scanout AXI read QoS %u -> %u", previous,
             (unsigned)AXI_ICM.mst_arqos_reg0.reg_gdma_mst2_arqos);
    return ESP_OK;
}
