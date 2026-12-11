#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/usb_serial_jtag.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_net_stack.h"

#include "cobs.h"
#include "tapif.h"
#include "serial_io.h"

#define CH_NET     0x01
#define RX_CHUNK   512
#define MAX_FRAME  1536
#define MAX_LINE   160
#define TX_BUF_SZ  (MAX_FRAME + MAX_FRAME / 254 + 4)

static const char *TAG = "serio";

static serial_text_cb_t s_on_line;
static struct netif *s_lwip_netif;
static uint8_t s_tx[TX_BUF_SZ];

static void rx_task(void *arg)
{
    uint8_t chunk[RX_CHUNK];
    static uint8_t frame[MAX_FRAME];
    static uint8_t decoded[MAX_FRAME];
    char line[MAX_LINE];
    size_t flen = 0;
    size_t llen = 0;
    bool in_frame = false;

    while (1) {
        int n = usb_serial_jtag_read_bytes(chunk, sizeof(chunk), pdMS_TO_TICKS(100));
        for (int i = 0; i < n; i++) {
            uint8_t b = chunk[i];
            if (b == CH_NET) {
                in_frame = true;
                flen = 0;
                continue;
            }
            if (in_frame) {
                if (b == 0x00) {
                    if (s_lwip_netif && flen > 0) {
                        int dl = cobs_decode(frame, flen, decoded, sizeof(decoded));
                        if (dl > 0) {
                            lwip_tapif_input(s_lwip_netif, decoded, (size_t)dl, NULL);
                        } else {
                            ESP_LOGW(TAG, "bad NET frame (%u bytes)", (unsigned)flen);
                        }
                    }
                    in_frame = false;
                } else if (flen < sizeof(frame)) {
                    frame[flen++] = b;
                } else {
                    in_frame = false; /* oversized frame: drop */
                }
                continue;
            }
            if (b == '\n' || b == '\r') {
                if (llen > 0 && s_on_line) {
                    line[llen] = '\0';
                    s_on_line(line);
                }
                llen = 0;
            } else if (llen < sizeof(line) - 1) {
                line[llen++] = (char)b;
            }
        }
    }
}

void *serial_io_create(serial_text_cb_t on_line)
{
    s_on_line = on_line;
    BaseType_t ok = xTaskCreate(rx_task, "ser_rx", 4096, NULL, 5, NULL);
    if (ok != pdPASS) {
        ESP_LOGE(TAG, "rx task create failed");
    }
    return (void *)&s_on_line; /* opaque singleton handle */
}

void serial_io_set_netif(esp_netif_t *tap)
{
    s_lwip_netif = (struct netif *)esp_netif_get_netif_impl(tap);
}

esp_err_t serial_io_output(void *h, void *buffer, size_t len)
{
    if (len == 0 || len > MAX_FRAME) {
        return ESP_ERR_INVALID_SIZE;
    }
    /* cobs_encode appends the 0x00 delimiter and returns body length */
    int enc = cobs_encode((const uint8_t *)buffer, len, s_tx + 1, sizeof(s_tx) - 1);
    if (enc < 0) {
        return ESP_ERR_INVALID_SIZE;
    }
    s_tx[0] = CH_NET;
    int total = enc + 1;
    if (usb_serial_jtag_write_bytes(s_tx, (size_t)total, pdMS_TO_TICKS(500)) != total) {
        ESP_LOGW(TAG, "serial tx incomplete (%d bytes)", total);
        return ESP_FAIL;
    }
    return ESP_OK;
}
