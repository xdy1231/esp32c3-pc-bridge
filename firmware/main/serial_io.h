/* USB-Serial-JTAG transport for the PC bridge link.
 *
 * Single CDC stream carries:
 *   - NET frames:   0x01 + COBS(Ethernet frame) + 0x00
 *   - CTRL text:    plain lines ending with \r\n (commands & status)
 *   - logs:         plain text (ESP_LOG) flowing to the host
 */
#pragma once
#include <stddef.h>
#include "esp_err.h"
#include "esp_netif.h"

typedef void (*serial_text_cb_t)(const char *line);

/* Starts the RX task; returns the driver handle for esp_netif_attach. */
void *serial_io_create(serial_text_cb_t on_line);

/* Binds the TAP esp_netif so decoded NET frames are delivered to lwIP. */
void serial_io_set_netif(esp_netif_t *tap);

/* esp_netif transmit callback: COBS-encode and write one NET frame. */
esp_err_t serial_io_output(void *h, void *buffer, size_t len);
