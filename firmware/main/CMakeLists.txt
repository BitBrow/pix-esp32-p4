idf_component_register(SRCS "board_display.c" "desktop.c" "usb_stream.c" "usb_descriptors.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES esp_lcd esp_driver_gpio esp_driver_ledc esp_hw_support esp_psram
                                     esp_driver_jpeg esp_driver_ppa esp_timer hal esp_hal_dma)
idf_component_get_property(tusb_lib espressif__tinyusb COMPONENT_LIB)
target_include_directories(${tusb_lib} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
