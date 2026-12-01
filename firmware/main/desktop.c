#include <inttypes.h>
#include <stdatomic.h>
#include "desktop.h"
#include "board_display.h"
#include "driver/jpeg_decode.h"
#include "driver/ppa.h"
#include "esp_check.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

enum {
    MAX_DECODE_BYTES = DESKTOP_WIDTH * DESKTOP_HEIGHT * 3,
    SCANOUT_BYTES = PANEL_WIDTH * PANEL_HEIGHT * 3,  // B, G, R in memory
    DECODE_BUFFERS = 2,
};
_Static_assert(DESKTOP_WIDTH == PANEL_HEIGHT && DESKTOP_HEIGHT == PANEL_WIDTH, "Rotation dimensions");
_Static_assert(DESKTOP_WIDTH % 16 == 0 && DESKTOP_HEIGHT % 16 == 0, "JPEG MCU alignment");
_Static_assert(PANEL_BUFFERS == 3, "Active, pending and writable scanout buffers");

typedef struct {
    uint8_t *pixels;  // Legacy landscape decode scratch; allocated on first use.
    unsigned output_index;
    bool direct;
    ppa_srm_color_mode_t mode;
    uint32_t session, light_epoch;
    int64_t received_us;
    int64_t decode_us;
} decoded_frame_t;

static const char *TAG = "desktop";
static esp_lcd_panel_handle_t panel;
static jpeg_decoder_handle_t decoder;
static ppa_client_handle_t rotator;
static void *scanout[PANEL_BUFFERS];
static decoded_frame_t decoded[DECODE_BUFFERS];
static QueueHandle_t free_slots, ready_slots;
// Exactly one token identifies the next writable framebuffer. Only the display
// task advances it, after the previous submission has crossed a DMA boundary.
static QueueHandle_t writable_output;

static void release_output(unsigned index)
{
    BaseType_t sent = xQueueSend(writable_output, &index, 0);
    configASSERT(sent == pdTRUE);
}
static SemaphoreHandle_t scan_boundary;
static _Atomic TickType_t decode_not_before;

static bool IRAM_ATTR on_scanout(esp_lcd_panel_handle_t p, esp_lcd_dpi_panel_event_data_t *event, void *ctx)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR((SemaphoreHandle_t)ctx, &woken);
    return woken == pdTRUE;
}

// Read the DC quantizer of table 0 to verify the host encoder over UART.
// A positive result is a JPEG table entry, not a JPEG quality percentage.
static unsigned jpeg_table0_dc(const uint8_t *data, size_t size)
{
    if (size < 2 || data[0] != 0xff || data[1] != 0xd8) return 0;
    size_t pos = 2;
    while (pos < size && data[pos] == 0xff) {
        while (pos < size && data[pos] == 0xff) ++pos;
        if (size - pos < 3) return 0;
        uint8_t marker = data[pos++];
        if (marker == 0xda || marker == 0xd9) return 0;  // SOS or EOI
        size_t length = ((size_t)data[pos] << 8) | data[pos + 1];
        if (length < 2 || length > size - pos) return 0;
        size_t end = pos + length;
        if (marker == 0xdb) {
            for (size_t t = pos + 2; t < end;) {
                uint8_t table = data[t++];
                size_t width = 1U + (table >> 4);
                if (width > 2 || end - t < 64 * width) return 0;
                if ((table & 15) == 0) {
                    return width == 1 ? data[t] : ((unsigned)data[t] << 8) | data[t + 1];
                }
                t += 64 * width;
            }
        }
        pos = end;
    }
    return 0;
}

static esp_err_t decode_frame(const desktop_frame_t *frame, decoded_frame_t *slot)
{
    int64_t start = esp_timer_get_time();
    jpeg_decode_picture_info_t info;
    ESP_RETURN_ON_ERROR(jpeg_decoder_get_info(frame->data, frame->size, &info), TAG, "JPEG header");
    uint32_t width = frame->native_portrait ? PANEL_WIDTH : DESKTOP_WIDTH;
    uint32_t height = frame->native_portrait ? PANEL_HEIGHT : DESKTOP_HEIGHT;
    ESP_RETURN_ON_FALSE(info.width == width && info.height == height, ESP_ERR_INVALID_SIZE, TAG, "JPEG geometry");
    // Let PPA convert native JPEG samples during rotation. This avoids a
    // full RGB888 intermediate write and read for subsampled JPEGs.
    ppa_srm_color_mode_t input_mode = PPA_SRM_COLOR_MODE_RGB888;
    size_t decoded_bytes = MAX_DECODE_BYTES;
    jpeg_decode_cfg_t decode = {
        .output_format = JPEG_DECODE_OUT_FORMAT_RGB888,
        .rgb_order = JPEG_DEC_RGB_ELEMENT_ORDER_BGR, .conv_std = JPEG_YUV_RGB_CONV_STD_BT601,
    };
    if (frame->native_portrait) {
        decoded_bytes = SCANOUT_BYTES;
    } else if (info.sample_method == JPEG_DOWN_SAMPLING_YUV420) {
        decode.output_format = JPEG_DECODE_OUT_FORMAT_YUV420;
        input_mode = PPA_SRM_COLOR_MODE_YUV420;
        decoded_bytes = MAX_DECODE_BYTES / 2;
    } else if (info.sample_method == JPEG_DOWN_SAMPLING_YUV422) {
        decode.output_format = JPEG_DECODE_OUT_FORMAT_YUV422;
        input_mode = PPA_SRM_COLOR_MODE_YUV422_YVYU;
        decoded_bytes = DESKTOP_WIDTH * DESKTOP_HEIGHT * 2;
    }
    if (!frame->native_portrait && !slot->pixels) {
        const jpeg_decode_memory_alloc_cfg_t mem = {.buffer_direction = JPEG_DEC_ALLOC_OUTPUT_BUFFER};
        size_t capacity;
        slot->pixels = jpeg_alloc_decoder_mem(MAX_DECODE_BYTES, &mem, &capacity);
        ESP_RETURN_ON_FALSE(slot->pixels, ESP_ERR_NO_MEM, TAG, "landscape scratch");
        assert(capacity >= MAX_DECODE_BYTES);
    }
    void *dst = frame->native_portrait ? scanout[slot->output_index] : slot->pixels;
    uint32_t output_size;
    ESP_RETURN_ON_ERROR(jpeg_decoder_process(decoder, &decode, frame->data, frame->size,
                                             dst, decoded_bytes, &output_size), TAG, "decode");
    ESP_RETURN_ON_FALSE(output_size == decoded_bytes, ESP_ERR_INVALID_SIZE, TAG, "JPEG output size");
    // Only examine the first decoded header in each USB session.
    static uint32_t logged_session = UINT32_MAX;
    static bool logged_portrait;
    if (logged_session != frame->session || logged_portrait != frame->native_portrait) {
        const char *sampling = info.sample_method == JPEG_DOWN_SAMPLING_YUV420 ? "4:2:0" :
                               info.sample_method == JPEG_DOWN_SAMPLING_YUV422 ? "4:2:2" :
                               info.sample_method == JPEG_DOWN_SAMPLING_YUV444 ? "4:4:4" : "gray";
        ESP_LOGI(TAG, "host JPEG %ux%u sampling=%s table0_dc=%u bytes=%" PRIu32 " path=%s",
                 (unsigned)info.width, (unsigned)info.height, sampling,
                 jpeg_table0_dc(frame->data, frame->size), frame->size,
                 frame->native_portrait ? "direct-rgb888" : "rotate-rgb888");
        logged_session = frame->session;
        logged_portrait = frame->native_portrait;
    }
    slot->mode = input_mode;
    slot->session = frame->session;
    slot->light_epoch = frame->light_epoch;
    slot->received_us = frame->received_us;
    slot->decode_us = esp_timer_get_time() - start;
    return ESP_OK;
}

static esp_err_t rotate_frame(const decoded_frame_t *slot, void *output)
{
    const ppa_srm_oper_config_t job = {
        .in = {.buffer = slot->pixels, .pic_w = DESKTOP_WIDTH, .pic_h = DESKTOP_HEIGHT,
               .block_w = DESKTOP_WIDTH, .block_h = DESKTOP_HEIGHT, .srm_cm = slot->mode,
               .yuv_range = PPA_COLOR_RANGE_FULL, .yuv_std = PPA_COLOR_CONV_STD_RGB_YUV_BT601},
        .out = {.buffer = output, .buffer_size = SCANOUT_BYTES, .pic_w = PANEL_WIDTH,
                .pic_h = PANEL_HEIGHT, .srm_cm = PPA_SRM_COLOR_MODE_RGB888},
        .rotation_angle = PPA_SRM_ROTATION_ANGLE_90,
        .scale_x = 1.0f, .scale_y = 1.0f, .mode = PPA_TRANS_MODE_BLOCKING,
    };
    return ppa_do_scale_rotate_mirror(rotator, &job);
}

static void return_slot(decoded_frame_t *slot)
{
    BaseType_t sent = xQueueSend(free_slots, &slot, 0);
    configASSERT(sent == pdTRUE);
}

static void display_task(void *arg)
{
    uint32_t presented = 0, count = 0, lit_session = 0;
    bool lit = false;
    int64_t last_log = 0, decode_us = 0, rotate_us = 0, wait_us = 0, age_us = 0;
    int64_t previous_rotation_us = 0, previous_submit = 0;
    for (;;) {
        if (lit && usb_stream_light_epoch() != lit_session) {
            ESP_ERROR_CHECK(board_display_set_brightness(0));
            lit = false;
        }
        decoded_frame_t *slot;
        if (!xQueueReceive(ready_slots, &slot, pdMS_TO_TICKS(200))) continue;
        const uint32_t session = slot->session, light = slot->light_epoch;
        const int64_t received = slot->received_us, decode_time = slot->decode_us;
        const int64_t start = esp_timer_get_time();
        const unsigned output = slot->output_index;
        if (!usb_stream_is_current(session)) {
            release_output(output);
            return_slot(slot);
            continue;
        }
        // Under sustained motion, sample a fresher USB image just before
        // the decoder needs to start. Do not hold the first update after idle.
        int64_t slack_us = previous_rotation_us - decode_time - 4000;
        TickType_t hold = 0;
        if (start - previous_submit < 4000 && slack_us > 0) {
            hold = pdMS_TO_TICKS((slack_us < 12000 ? slack_us : 12000) / 1000);
        }
        atomic_store(&decode_not_before, xTaskGetTickCount() + hold);
        esp_err_t err = slot->direct ? ESP_OK : rotate_frame(slot, scanout[output]);
        return_slot(slot);  // JPEG hardware may reuse the source immediately.
        if (err != ESP_OK) {
            release_output(output);
            ESP_LOGE(TAG, "rotation: %s", esp_err_to_name(err));
            continue;
        }
        int64_t rotated = esp_timer_get_time();
        // DMA completion latches the last submitted buffer. Three buffers let
        // PPA finish a new image while the previous one waits for scanout.
        if (!xSemaphoreTake(scan_boundary, pdMS_TO_TICKS(120))) {
            release_output(output);
            ESP_LOGE(TAG, "scanout stalled");
            continue;
        }
        if (!usb_stream_is_current(session)) {
            release_output(output);
            continue;
        }
        ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(panel, 0, 0, PANEL_WIDTH, PANEL_HEIGHT, scanout[output]));
        // Both the render task and the display ISR are on CPU0. Discard any
        // pre-submission completion before allowing the next swap.
        xSemaphoreTake(scan_boundary, 0);
        release_output((output + 1) % PANEL_BUFFERS);
        int64_t now = esp_timer_get_time();
        previous_rotation_us = rotated - start;
        previous_submit = now;
        if (!lit) {
            ESP_ERROR_CHECK(board_display_set_brightness(45));
            lit = true;
        }
        lit_session = light;
        presented++;
        count++;
        decode_us += decode_time;
        rotate_us += rotated - start;
        wait_us += now - rotated;
        age_us += now - received;
        if (presented == 1 || now - last_log >= 3000000) {
            ESP_LOGI(TAG, "presented=%" PRIu32 " avg us: decode=%" PRId64 " rotate=%" PRId64
                     " wait_submit=%" PRId64 " rx_to_submit=%" PRId64,
                     presented, decode_us / count, rotate_us / count, wait_us / count, age_us / count);
            last_log = now;
            count = 0;
            decode_us = rotate_us = wait_us = age_us = 0;
        }
    }
}

void app_main(void)
{
    free_slots = xQueueCreate(DECODE_BUFFERS, sizeof(decoded_frame_t *));
    ready_slots = xQueueCreate(DECODE_BUFFERS, sizeof(decoded_frame_t *));
    scan_boundary = xSemaphoreCreateBinary();
    writable_output = xQueueCreate(1, sizeof(unsigned));
    ESP_ERROR_CHECK(free_slots && ready_slots && writable_output && scan_boundary ? ESP_OK : ESP_ERR_NO_MEM);
    release_output(1);  // The DPI driver starts scanning buffer 0.
    ESP_ERROR_CHECK(board_display_prepare(&panel));
    ESP_ERROR_CHECK(esp_lcd_dpi_panel_get_frame_buffer(panel, PANEL_BUFFERS, &scanout[0], &scanout[1], &scanout[2]));
    const esp_lcd_dpi_panel_event_callbacks_t cb = {.on_frame_buf_complete = on_scanout};
    ESP_ERROR_CHECK(esp_lcd_dpi_panel_register_event_callbacks(panel, &cb, scan_boundary));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
    const jpeg_decode_engine_cfg_t jpeg = {.timeout_ms = 160};
    ESP_ERROR_CHECK(jpeg_new_decoder_engine(&jpeg, &decoder));
    for (size_t i = 0; i < DECODE_BUFFERS; ++i) {
        return_slot(&decoded[i]);
    }
    const ppa_client_config_t ppa = {.oper_type = PPA_OPERATION_SRM};
    ESP_ERROR_CHECK(ppa_register_client(&ppa, &rotator));
    ESP_ERROR_CHECK(usb_stream_start());
    ESP_ERROR_CHECK(xTaskCreatePinnedToCore(display_task, "scanout", 4096, NULL, 4, NULL, 0)
                    == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
    for (;;) {
        // Get an output slot first so waiting for PPA never ages a JPEG in hand.
        decoded_frame_t *slot;
        xQueueReceive(free_slots, &slot, portMAX_DELAY);
        int32_t ticks_left = (int32_t)(atomic_load(&decode_not_before) - xTaskGetTickCount());
        if (ticks_left > 0 && ticks_left <= (int32_t)pdMS_TO_TICKS(12)) {
            vTaskDelay((TickType_t)ticks_left);
        }
        desktop_frame_t frame;
        if (usb_stream_receive(&frame)) {
            // Native portrait decodes into the final framebuffer. A landscape
            // source can decode into scratch while PPA rotates the prior frame.
            slot->direct = frame.native_portrait;
            if (slot->direct) xQueueReceive(writable_output, &slot->output_index, portMAX_DELAY);
            bool ready = usb_stream_is_current(frame.session) && decode_frame(&frame, slot) == ESP_OK;
            usb_stream_release(&frame);
            if (ready) {
                if (!slot->direct) xQueueReceive(writable_output, &slot->output_index, portMAX_DELAY);
                BaseType_t sent = xQueueSend(ready_slots, &slot, portMAX_DELAY);
                configASSERT(sent == pdTRUE);
                continue;
            }
            if (slot->direct) release_output(slot->output_index);
        }
        return_slot(slot);
    }
}
