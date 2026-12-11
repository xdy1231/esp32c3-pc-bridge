idf_component_register(SRCS "main.c" "tapif.c" "cobs.c" "serial_io.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES esp_wifi nvs esp_netif lwip esp_event
                                     esp_driver_usb_serial_jtag)
