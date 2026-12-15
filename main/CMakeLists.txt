idf_component_register(SRCS "bringup_main.c" "fps_benchmark.c" "live_preview.c" "pin_probe.c" "alert_service.c" "detect_service.c" "detect_eval.c" INCLUDE_DIRS "."
                       REQUIRES esp_psram spi_flash heap log board_io bringup_logic alert_logic eye_decision eye_calib face_eye esp_timer vfs espressif__esp32-camera esp_driver_usb_serial_jtag esp_driver_gpio esp_driver_ledc)
