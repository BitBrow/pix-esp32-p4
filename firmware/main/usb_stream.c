/* Both bulk streams use the 16-byte ESP usb_extend_screen header. The two
 * parsers live on the USB task. The decoder borrows complete immutable JPEGs. */
#include <inttypes.h>
#include <stdatomic.h>
#include <string.h>
#include "desktop.h"
#include "board_display.h"
#include "driver/gpio.h"
#include "driver/jpeg_decode.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "esp_private/usb_phy.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "tusb.h"

static const char *TAG = "usb_desktop";
enum { FRAME_SLOTS = 5, JPEG_TYPE = 3, MODE_TYPE = 254, END_TYPE = 255, VBUS_PRESENT_N = 20 };
#define STATUS_LEASE_US INT64_C(3500000)
typedef struct __attribute__((packed)) {
    uint16_t crc;
    uint8_t type, command;
    uint16_t x, y, width, height;
    uint32_t length_and_id;
} frame_header_t;
_Static_assert(sizeof(frame_header_t) == 16, "Incorrect frame header layout");

typedef struct {
    frame_header_t header;
    size_t header_used, remaining;
    desktop_frame_t frame;
} stream_parser_t;

static stream_parser_t parsers[USB_DISPLAY_IFACES];
static struct {
    uint8_t *data;
    _Atomic unsigned refs;
} pool[FRAME_SLOTS];
static QueueHandle_t free_buffers, ready_frames;
static _Atomic uint32_t generation, light_epoch;
static desktop_frame_t last_desktop;
static int64_t status_until;

static void retain(const desktop_frame_t *frame)
{
    atomic_fetch_add(&pool[frame->buffer_index].refs, 1);
}

void usb_stream_release(const desktop_frame_t *frame)
{
    unsigned previous = atomic_fetch_sub(&pool[frame->buffer_index].refs, 1);
    configASSERT(previous > 0);
    if (previous == 1) {
        BaseType_t sent = xQueueSend(free_buffers, &frame->buffer_index, 0);
        configASSERT(sent == pdTRUE);
    }
}

bool usb_stream_receive(desktop_frame_t *frame)
{
    return xQueueReceive(ready_frames, frame, pdMS_TO_TICKS(250)) == pdTRUE;
}

bool usb_stream_is_current(uint32_t session)
{
    return session == atomic_load(&generation);
}

uint32_t usb_stream_light_epoch(void)
{
    return atomic_load(&light_epoch);
}

static void drop_pending(void)
{
    desktop_frame_t pending;
    if (xQueueReceive(ready_frames, &pending, 0) == pdTRUE) usb_stream_release(&pending);
}

static void publish(desktop_frame_t frame)
{
    // The queue owns one reference independently of the latest-desktop cache.
    // Replacing its previous item drops stale motion without copying payloads.
    frame.session = atomic_load(&generation);
    frame.light_epoch = usb_stream_light_epoch();
    retain(&frame);
    drop_pending();
    BaseType_t sent = xQueueSend(ready_frames, &frame, 0);
    configASSERT(sent == pdTRUE);
}

static void reset_parser(stream_parser_t *p)
{
    if (p->frame.data) usb_stream_release(&p->frame);
    memset(p, 0, sizeof(*p));
}

static void select_status(bool status)
{
    bool was_status = status_until != 0;
    status_until = status ? esp_timer_get_time() + STATUS_LEASE_US : 0;
    if (status == was_status) return;
    atomic_fetch_add(&generation, 1);
    drop_pending();
    if (!status) {
        if (last_desktop.data) {
            desktop_frame_t replay = last_desktop;
            replay.received_us = esp_timer_get_time();
            publish(replay);
        } else {
            // No IDD is installed or no desktop has arrived in this USB session.
            atomic_fetch_add(&light_epoch, 1);
        }
    }
    ESP_LOGI(TAG, "source=%s", status ? "status" : "desktop");
}

void usb_status_reset(void)
{
    reset_parser(&parsers[USB_STATUS_IFACE]);
    select_status(false);
}

static void reset_streams(void)
{
    atomic_fetch_add(&generation, 1);
    atomic_fetch_add(&light_epoch, 1);
    drop_pending();
    for (unsigned i = 0; i < USB_DISPLAY_IFACES; ++i) reset_parser(&parsers[i]);
    if (last_desktop.data) usb_stream_release(&last_desktop);
    last_desktop.data = NULL;
    status_until = 0;
}

static void start_payload(uint8_t itf, stream_parser_t *p)
{
    const frame_header_t *h = &p->header;
    p->remaining = h->type == END_TYPE ? 0 : h->length_and_id >> 10;
    if (itf == USB_STATUS_IFACE && h->type == MODE_TYPE && !p->remaining &&
        !h->x && !h->y && !h->width && !h->height && h->command <= 1) {
        select_status(h->command == 1);
        return;
    }
    bool native = h->width == PANEL_WIDTH && h->height == PANEL_HEIGHT;
    bool landscape = itf == USB_DESKTOP_IFACE && h->width == DESKTOP_WIDTH && h->height == DESKTOP_HEIGHT;
    if (h->type != JPEG_TYPE || h->x || h->y || (!native && !landscape) ||
        p->remaining < 4 || p->remaining > JPEG_LIMIT) {
        if (h->type != END_TYPE) {
            ESP_LOGW(TAG, "skip iface=%u type=%u area=%ux%u bytes=%u",
                     itf, h->type, h->width, h->height, (unsigned)p->remaining);
        }
        return;
    }
    if (itf == USB_STATUS_IFACE && !status_until) return;
    uint8_t index;
    if (xQueueReceive(free_buffers, &index, 0) != pdTRUE) return;
    atomic_store(&pool[index].refs, 1);
    p->frame = (desktop_frame_t){
        .buffer_index = index, .data = pool[index].data, .native_portrait = native,
        .received_us = esp_timer_get_time(),
    };
}

static void finish_frame(uint8_t itf, stream_parser_t *p)
{
    // Keeping a reference lets a desktop which has completely stopped updating
    // reappear on mouse entry or lease expiry, without another Windows frame.
    if (itf == USB_DESKTOP_IFACE) {
        if (last_desktop.data) usb_stream_release(&last_desktop);
        last_desktop = p->frame;
        retain(&last_desktop);
        if (!status_until) publish(p->frame);
    } else if (status_until) {
        status_until = esp_timer_get_time() + STATUS_LEASE_US;
        publish(p->frame);
    }
    usb_stream_release(&p->frame);
    p->frame.data = NULL;
}

static void feed_bytes(uint8_t itf, const uint8_t *bytes, size_t len)
{
    stream_parser_t *p = &parsers[itf];
    while (len) {
        if (!p->remaining) {
            size_t n = sizeof(p->header) - p->header_used;
            if (n > len) n = len;
            memcpy((uint8_t *)&p->header + p->header_used, bytes, n);
            p->header_used += n;
            bytes += n;
            len -= n;
            if (p->header_used == sizeof(p->header)) {
                p->header_used = 0;
                start_payload(itf, p);
            }
            continue;
        }
        size_t n = len < p->remaining ? len : p->remaining;
        if (p->frame.data) {
            memcpy(p->frame.data + p->frame.size, bytes, n);
            p->frame.size += n;
        }
        p->remaining -= n;
        bytes += n;
        len -= n;
        if (!p->remaining && p->frame.data) finish_frame(itf, p);
    }
}

void tud_vendor_rx_cb(uint8_t itf, const uint8_t *buf, uint16_t size)
{
    if (itf < USB_DISPLAY_IFACES) feed_bytes(itf, buf, size);
}
void tud_mount_cb(void)
{
    reset_streams();
    ESP_LOGI(TAG, "USB mounted (%s)", tud_speed_get() == TUSB_SPEED_HIGH ? "high speed" : "full speed");
}
void tud_umount_cb(void)
{
    reset_streams();
    ESP_LOGI(TAG, "USB unmounted");
}

static void usb_task(void *arg)
{
    ESP_ERROR_CHECK(tusb_init() ? ESP_OK : ESP_FAIL);
    bool attached = true;
    for (;;) {
        bool powered = gpio_get_level(VBUS_PRESENT_N) == 0;
        if (powered != attached) {
            if (powered) {
                tud_connect();
            } else {
                tud_disconnect();
                reset_streams();
            }
            attached = powered;
            ESP_LOGI(TAG, "VBUS %s", powered ? "present" : "absent");
        }
        tud_task_ext(10, false);
        // The app may be halfway through a JPEG when its lease expires. Keep
        // draining the announced payload so the next command remains aligned.
        if (status_until && esp_timer_get_time() >= status_until) select_status(false);
    }
}

esp_err_t usb_stream_start(void)
{
    free_buffers = xQueueCreate(FRAME_SLOTS, sizeof(uint8_t));
    ready_frames = xQueueCreate(1, sizeof(desktop_frame_t));
    ESP_RETURN_ON_FALSE(free_buffers && ready_frames, ESP_ERR_NO_MEM, TAG, "frame queues");
    const jpeg_decode_memory_alloc_cfg_t cfg = {.buffer_direction = JPEG_DEC_ALLOC_INPUT_BUFFER};
    for (uint8_t i = 0; i < FRAME_SLOTS; ++i) {
        size_t actual;
        pool[i].data = jpeg_alloc_decoder_mem(JPEG_LIMIT, &cfg, &actual);
        ESP_RETURN_ON_FALSE(pool[i].data && actual >= JPEG_LIMIT, ESP_ERR_NO_MEM, TAG, "JPEG input");
        BaseType_t sent = xQueueSend(free_buffers, &i, 0);
        configASSERT(sent == pdTRUE);
    }
    const gpio_config_t vbus = {.pin_bit_mask = 1ULL << VBUS_PRESENT_N, .mode = GPIO_MODE_INPUT};
    ESP_RETURN_ON_ERROR(gpio_config(&vbus), TAG, "VBUS monitor");
    usb_descriptors_init();
    usb_phy_handle_t phy;
    const usb_phy_config_t phy_cfg = {
        .controller = USB_PHY_CTRL_OTG, .target = USB_PHY_TARGET_UTMI,
        .otg_mode = USB_OTG_MODE_DEVICE, .otg_speed = USB_PHY_SPEED_HIGH,
    };
    ESP_RETURN_ON_ERROR(usb_new_phy(&phy_cfg, &phy), TAG, "HS PHY");
    ESP_LOGI(TAG, "USB desktop and WinUSB status ready, GPIO20=%d", gpio_get_level(VBUS_PRESENT_N));
    return xTaskCreatePinnedToCore(usb_task, "usb_display", 6144, NULL, 10, NULL, 1)
           == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
