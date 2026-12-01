/* MI_00 uses the ESP usb_extend_screen IDD. MI_01 uses Windows' in-box WinUSB driver. */
#include <stdio.h>
#include <string.h>
#include <uchar.h>
#include "esp_mac.h"
#include "tusb.h"
#include "desktop.h"
#include "board_display.h"

static char serial_number[20];
static char display_caps[64];
static const tusb_desc_device_t device = {
    .bLength = sizeof(tusb_desc_device_t), .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0210, .bMaxPacketSize0 = 64, .idVendor = 0x303a, .idProduct = 0x2986,
    .bcdDevice = 0x0200, .iManufacturer = 1, .iProduct = 2, .iSerialNumber = 3,
    .bNumConfigurations = 1,
};
#define VIDEO_CONFIG(kind, packet) \
    9, kind, U16_TO_U8S_LE(TUD_CONFIG_DESC_LEN + USB_DISPLAY_IFACES * TUD_VENDOR_DESC_LEN), \
    USB_DISPLAY_IFACES, 1, 0, 0x80, 50, \
    TUD_VENDOR_DESCRIPTOR(USB_DESKTOP_IFACE, 4, 0x01, 0x81, packet), \
    TUD_VENDOR_DESCRIPTOR(USB_STATUS_IFACE, 5, 0x02, 0x82, packet)
static const uint8_t hs_config[] = {VIDEO_CONFIG(TUSB_DESC_CONFIGURATION, 512)};
static const uint8_t fs_config[] = {VIDEO_CONFIG(TUSB_DESC_CONFIGURATION, 64)};
static const uint8_t other_fs[] = {VIDEO_CONFIG(TUSB_DESC_OTHER_SPEED_CONFIG, 64)};
static const uint8_t other_hs[] = {VIDEO_CONFIG(TUSB_DESC_OTHER_SPEED_CONFIG, 512)};
static const uint8_t qualifier[] = {10, TUSB_DESC_DEVICE_QUALIFIER, 0x10, 0x02, 0, 0, 0, 64, 1, 0};

enum { MS_VENDOR_REQUEST = 0x51, GET_CAPS = 0x52, RESET_STATUS = 0x53 };
// MS OS 2.0 configuration/function subsets scope WINUSB exclusively to MI_01.
// All fields below are little endian on ESP32-P4. REG_MULTI_SZ ends in two NULs.
static const struct __attribute__((packed)) {
    uint16_t set_len, set_type;
    uint32_t windows_version;
    uint16_t total_len;
    uint16_t config_len, config_type;
    uint8_t config_index, config_reserved;
    uint16_t config_total;
    uint16_t function_len, function_type;
    uint8_t first_interface, function_reserved;
    uint16_t function_total;
    uint16_t id_len, id_type;
    char compatible_id[8], sub_id[8];
    uint16_t property_len, property_type, data_type, name_len;
    char16_t property_name[21];
    uint16_t data_len;
    char16_t guid_list[40];
} ms_os20 = {
    .set_len = 10, .windows_version = 0x06030000, .total_len = sizeof(ms_os20),
    .config_len = 8, .config_type = 1, .config_total = sizeof(ms_os20) - 10,
    .function_len = 8, .function_type = 2, .first_interface = USB_STATUS_IFACE,
    .function_total = sizeof(ms_os20) - 18,
    .id_len = 20, .id_type = 3, .compatible_id = "WINUSB",
    .property_len = 132, .property_type = 4, .data_type = 7, .name_len = 42,
    .property_name = u"DeviceInterfaceGUIDs", .data_len = 80,
    .guid_list = u"{B927CE29-0AFA-4E6A-BB91-C793203974C1}\0",
};
_Static_assert(sizeof(ms_os20) == 178, "MS OS 2.0 descriptor layout");
static const uint8_t bos[] = {
    TUD_BOS_DESCRIPTOR(TUD_BOS_DESC_LEN + TUD_BOS_MICROSOFT_OS_DESC_LEN, 1),
    TUD_BOS_MS_OS_20_DESCRIPTOR(sizeof(ms_os20), MS_VENDOR_REQUEST),
};
static const uint8_t status_caps[] = {
    'P', '4', 'D', 'S', U16_TO_U8S_LE(PANEL_WIDTH), U16_TO_U8S_LE(PANEL_HEIGHT), U32_TO_U8S_LE(JPEG_LIMIT),
};

bool tud_vendor_control_xfer_cb(uint8_t rhport, uint8_t stage, tusb_control_request_t const *req)
{
    if (stage != CONTROL_STAGE_SETUP) return true;
    if (req->bmRequestType == 0xc0 && req->bRequest == MS_VENDOR_REQUEST && req->wIndex == 7 && req->wValue == 0) {
        return tud_control_xfer(rhport, req, (void *)&ms_os20, sizeof(ms_os20));
    }
    if (req->wIndex != USB_STATUS_IFACE || req->wValue != 0) return false;
    if (req->bmRequestType == 0xc1 && req->bRequest == GET_CAPS) {
        return tud_control_xfer(rhport, req, (void *)status_caps, sizeof(status_caps));
    }
    if (req->bmRequestType == 0x41 && req->bRequest == RESET_STATUS && req->wLength == 0) {
        usb_status_reset();
        return tud_control_status(rhport, req);
    }
    return false;
}

void usb_descriptors_init(void)
{
    uint8_t mac[6];
    ESP_ERROR_CHECK(esp_read_mac(mac, ESP_MAC_BASE));
    snprintf(serial_number, sizeof(serial_number), "P4%02X%02X%02X%02X%02X%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    snprintf(display_caps, sizeof(display_caps), "esp32p4udisp0_R%ux%u_Ejpg%u_Fps%u_Bl%u",
             PANEL_WIDTH, PANEL_HEIGHT, JPEG_QUALITY, DESKTOP_FPS, JPEG_LIMIT / 1024U);
}
uint8_t const *tud_descriptor_device_cb(void) { return (const uint8_t *)&device; }
uint8_t const *tud_descriptor_device_qualifier_cb(void) { return qualifier; }
uint8_t const *tud_descriptor_bos_cb(void) { return bos; }
uint8_t const *tud_descriptor_configuration_cb(uint8_t idx)
{
    return idx ? NULL : (tud_speed_get() == TUSB_SPEED_HIGH ? hs_config : fs_config);
}
uint8_t const *tud_descriptor_other_speed_configuration_cb(uint8_t idx)
{
    return idx ? NULL : (tud_speed_get() == TUSB_SPEED_HIGH ? other_fs : other_hs);
}
uint16_t const *tud_descriptor_string_cb(uint8_t idx, uint16_t lang)
{
    static uint16_t desc[64];
    static const char *const strings[] = {NULL, "Espressif", display_caps, serial_number, display_caps, "P4 Status"};
    if (idx >= sizeof(strings) / sizeof(strings[0])) return NULL;
    size_t count = 1;
    if (idx == 0) {
        desc[1] = 0x0409;
    } else {
        count = strlen(strings[idx]);
        for (size_t i = 0; i < count; ++i) desc[i + 1] = (uint8_t)strings[idx][i];
    }
    desc[0] = (TUSB_DESC_STRING << 8) | (2 + count * 2);
    return desc;
}
