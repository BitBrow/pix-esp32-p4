#pragma once

#include "esp_lcd_panel_ops.h"

enum { PANEL_WIDTH = 800, PANEL_HEIGHT = 1280 };

/* Prepare a single RGB888 frame buffer with backlight off. Start scanout
 * with esp_lcd_panel_init() after filling the first frame. */
esp_err_t board_display_prepare(esp_lcd_panel_handle_t *panel);
esp_err_t board_display_set_brightness(unsigned percent);
