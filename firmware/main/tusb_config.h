#pragma once
#define CFG_TUSB_OS                  OPT_OS_FREERTOS
#define CFG_TUSB_OS_INC_PATH         freertos/
#define CFG_TUSB_RHPORT1_MODE        (OPT_MODE_DEVICE | OPT_MODE_HIGH_SPEED)
#define CFG_TUD_ENABLED              1
#define CFG_TUD_ENDPOINT0_SIZE       64
#define CFG_TUD_VENDOR               2
#define CFG_TUD_VENDOR_RX_BUFSIZE    0
#define CFG_TUD_VENDOR_TX_BUFSIZE    0
#define CFG_TUD_VENDOR_RX_EPSIZE     512
#define CFG_TUD_VENDOR_TX_EPSIZE     512
