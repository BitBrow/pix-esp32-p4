#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define DESKTOP_WIDTH 1280
#define DESKTOP_HEIGHT 800
#define JPEG_LIMIT 750000
#define DESKTOP_FPS 50
#define JPEG_QUALITY 9  // xfz1986 Ejpg9 requests libjpeg quality 90.

enum { USB_DESKTOP_IFACE = 0, USB_STATUS_IFACE = 1, USB_DISPLAY_IFACES = 2 };

typedef struct {
    uint8_t *data;
    uint32_t size;
    bool native_portrait;
    uint8_t buffer_index;
    uint32_t session;  // Selected source generation; rejects in-flight work after a switch.
    uint32_t light_epoch;  // Changes only when the old image should actually go dark.
    int64_t received_us;
} desktop_frame_t;

esp_err_t usb_stream_start(void);
bool usb_stream_receive(desktop_frame_t *frame);
void usb_stream_release(const desktop_frame_t *frame);
bool usb_stream_is_current(uint32_t session);
uint32_t usb_stream_light_epoch(void);
void usb_status_reset(void);
void usb_descriptors_init(void);
