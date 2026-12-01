#pragma once

#include "esp_lcd_panel_ops.h"

enum { PANEL_WIDTH = 800, PANEL_HEIGHT = 1280, PANEL_BUFFERS = 3 };

/* Prepare RGB888 scanout buffers with the backlight off. */
esp_err_t board_display_prepare(esp_lcd_panel_handle_t *panel);
esp_err_t board_display_set_brightness(unsigned percent);
