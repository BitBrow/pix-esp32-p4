#include <inttypes.h>
#include <stdint.h>
#include "board_display.h"
#include "esp_attr.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "panel_test";

/* RGB888 scanout uses B, G, R bytes in increasing memory addresses. */
typedef struct { uint8_t b, g, r; } pixel_t;
_Static_assert(sizeof(pixel_t) == 3, "RGB888 pixels must be packed");

static void draw_test_card(pixel_t *frame)
{
    static const pixel_t bars[8] = {
        {255, 255, 255}, {0, 255, 255}, {255, 255, 0}, {0, 255, 0},
        {255, 0, 255}, {0, 0, 255}, {255, 0, 0}, {0, 0, 0},
    };
    for (int y = 0; y < PANEL_HEIGHT; ++y) {
        for (int x = 0; x < PANEL_WIDTH; ++x) {
            pixel_t p = bars[x * 8 / PANEL_WIDTH];
            if (y >= PANEL_HEIGHT * 3 / 4) {
                uint8_t grey = (uint8_t)(x * 255 / (PANEL_WIDTH - 1));
                p = (pixel_t){grey, grey, grey};
            }
            if (x < 3 || y < 3 || x >= PANEL_WIDTH - 3 || y >= PANEL_HEIGHT - 3) {
                p = (pixel_t){255, 255, 255};
            }
            frame[y * PANEL_WIDTH + x] = p;
        }
    }
}

static bool IRAM_ATTR frame_complete(esp_lcd_panel_handle_t panel,
                                     esp_lcd_dpi_panel_event_data_t *event, void *task)
{
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR((TaskHandle_t)task, &woken);
    return woken == pdTRUE;
}

void app_main(void)
{
    esp_lcd_panel_handle_t panel;
    ESP_ERROR_CHECK(board_display_prepare(&panel));
    void *frame;
    ESP_ERROR_CHECK(esp_lcd_dpi_panel_get_frame_buffer(panel, 1, &frame));
    draw_test_card(frame);
    ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(panel, 0, 0, PANEL_WIDTH, PANEL_HEIGHT, frame));
    const esp_lcd_dpi_panel_event_callbacks_t callbacks = {.on_frame_buf_complete = frame_complete};
    ESP_ERROR_CHECK(esp_lcd_dpi_panel_register_event_callbacks(panel, &callbacks, xTaskGetCurrentTaskHandle()));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel));

    /* Leave the backlight off until scanout is running and the glass has settled. */
    vTaskDelay(pdMS_TO_TICKS(250));
    uint32_t frames = ulTaskNotifyTake(pdTRUE, 0);
    if (frames < 2) {
        ESP_LOGE(TAG, "No sustained scanout: %" PRIu32 " frames in 250 ms", frames);
        ESP_ERROR_CHECK(esp_lcd_dpi_panel_register_event_callbacks(panel,
                        &(esp_lcd_dpi_panel_event_callbacks_t){0}, NULL));
        return;
    }
    ESP_ERROR_CHECK(board_display_set_brightness(45));
    ESP_LOGI(TAG, "TEST CARD 800x1280 RGB888, initial frames=%" PRIu32 ", backlight=45%%", frames);
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(5000));
        frames = ulTaskNotifyTake(pdTRUE, 0);
        ESP_LOGI(TAG, "scanout: %" PRIu32 " frames / 5 s", frames);
    }
}
