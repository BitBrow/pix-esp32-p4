idf_component_register(SRCS "board_display.c" "panel_test.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES esp_lcd esp_driver_gpio esp_driver_ledc esp_hw_support esp_psram)
