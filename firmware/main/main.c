/* esp32c3-pc-bridge firmware v0.2 — WiFi STA + serial TAP tunnel + NAPT.
 *
 * The board connects to a WiFi uplink and exposes a virtual TAP interface
 * over the USB serial link. The PC side (TAP-Windows adapter + daemon) gets
 * a 10.0.0.x address; the board NATs its traffic onto the WiFi network
 * (lwIP built-in NAPT, CONFIG_LWIP_IPV4_NAPT).
 *
 * WiFi credentials live in NVS and are configured over the serial CTRL
 * channel (text lines), so they never enter the repository:
 *   wifi <ssid> <password>   save credentials and connect
 *   forget                   erase credentials
 *   scan                     list nearby access points
 *   status                   show connection state
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "nvs_flash.h"
#include "nvs.h"

#include "tapif.h"
#include "serial_io.h"

static const char *TAG = "bridge";

#define NVS_NS        "wifi"
#define NVS_KEY_SSID  "ssid"
#define NVS_KEY_PASS  "pass"
#define MAX_RETRY     5
#define EVENT_BIT_GOT_IP BIT0

/* Serial-side TAP subnet (board = gateway) */
#define TAP_IP_ADDR   ESP_IP4TOADDR(10, 0, 0, 1)
#define TAP_NETMASK   ESP_IP4TOADDR(255, 255, 255, 0)

static EventGroupHandle_t s_wifi_events;
static char s_ssid[33];
static char s_pass[64];
static bool s_have_creds = false;
static int s_retry_num = 0;
static esp_netif_t *s_tap_netif;

static void save_creds(const char *ssid, const char *pass)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_str(h, NVS_KEY_SSID, ssid);
        nvs_set_str(h, NVS_KEY_PASS, pass);
        nvs_commit(h);
        nvs_close(h);
    }
}

static void erase_creds(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_erase_key(h, NVS_KEY_SSID);
        nvs_erase_key(h, NVS_KEY_PASS);
        nvs_commit(h);
        nvs_close(h);
    }
}

static bool load_creds(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    size_t slen = sizeof(s_ssid), plen = sizeof(s_pass);
    esp_err_t e1 = nvs_get_str(h, NVS_KEY_SSID, s_ssid, &slen);
    esp_err_t e2 = nvs_get_str(h, NVS_KEY_PASS, s_pass, &plen);
    nvs_close(h);
    return e1 == ESP_OK && e2 == ESP_OK && slen > 1;
}

static void connect_sta(void)
{
    wifi_config_t wc = {0};
    strcpy((char *)wc.sta.ssid, s_ssid);
    strcpy((char *)wc.sta.password, s_pass);
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wc));
    s_retry_num = 0;
    esp_wifi_connect();
}

static void event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (s_have_creds) {
            connect_sta();
        }
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        if (s_have_creds && s_retry_num < MAX_RETRY) {
            s_retry_num++;
            ESP_LOGW(TAG, "disconnected, retry %d/%d", s_retry_num, MAX_RETRY);
            esp_wifi_connect();
        } else {
            ESP_LOGE(TAG, "wifi connect failed (no AP or bad credentials)");
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = (ip_event_got_ip_t *)data;
        ESP_LOGI(TAG, "WiFi connected, ip: " IPSTR, IP2STR(&e->ip_info.ip));
        xEventGroupSetBits(s_wifi_events, EVENT_BIT_GOT_IP);
    }
}

static void scan_cmd(void)
{
    wifi_scan_config_t sc = {0};
    esp_err_t err = esp_wifi_scan_start(&sc, true);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "scan start failed: %s", esp_err_to_name(err));
        return;
    }
    uint16_t num = 0;
    esp_wifi_scan_get_ap_num(&num);
    if (num == 0) {
        printf("AP none\n");
        return;
    }
    wifi_ap_record_t *recs = calloc(num, sizeof(wifi_ap_record_t));
    if (!recs) {
        return;
    }
    esp_wifi_scan_get_ap_records(&num, recs);
    for (int i = 0; i < (int)num; i++) {
        printf("AP %s %d %d\n", (char *)recs[i].ssid, recs[i].rssi, recs[i].primary);
    }
    free(recs);
    printf("END\n");
}

static void status_cmd(void)
{
    EventBits_t bits = xEventGroupGetBits(s_wifi_events);
    printf("creds %s\n", s_have_creds ? "stored" : "none");
    if (s_have_creds) {
        printf("ssid %s\n", s_ssid);
    }
    printf("state %s\n", (bits & EVENT_BIT_GOT_IP) ? "connected" : "disconnected");
}

static void handle_line(char *line)
{
    if (strncmp(line, "wifi ", 5) == 0) {
        char *sp = line + 5;
        char *sep = strchr(sp, ' ');
        if (!sep) {
            printf("usage wifi <ssid> <password>\n");
            return;
        }
        *sep = '\0';
        char *ssid = sp, *pass = sep + 1;
        if (*ssid == '\0') {
            printf("usage wifi <ssid> <password>\n");
            return;
        }
        save_creds(ssid, pass);
        strcpy(s_ssid, ssid);
        strcpy(s_pass, pass);
        s_have_creds = true;
        esp_wifi_disconnect();
        connect_sta();
        printf("OK connecting %s\n", ssid);
    } else if (strcmp(line, "forget") == 0) {
        erase_creds();
        s_have_creds = false;
        esp_wifi_disconnect();
        printf("OK erased\n");
    } else if (strcmp(line, "scan") == 0) {
        scan_cmd();
    } else if (strcmp(line, "status") == 0) {
        status_cmd();
    } else if (strcmp(line, "help") == 0) {
        printf("commands wifi <ssid> <pass> | forget | scan | status | help\n");
    } else {
        printf("ERR unknown '%s'\n", line);
    }
}

static void setup_serial_tap(void)
{
    esp_netif_driver_ifconfig_t driver_cfg = {
        .handle = serial_io_create(handle_line),
        .transmit = serial_io_output,
    };
    struct esp_netif_netstack_config stack_cfg = {
        .lwip = {
            .init_fn = lwip_tapif_init,
            .input_fn = lwip_tapif_input,
        }
    };
    esp_netif_ip_info_t ip_info = {
        .ip = { .addr = TAP_IP_ADDR },
        .gw = { .addr = TAP_IP_ADDR },
        .netmask = { .addr = TAP_NETMASK },
    };
    esp_netif_inherent_config_t base_cfg = {
        .if_key = "SER",
        .if_desc = "serial-tap",
        .flags = ESP_NETIF_FLAG_AUTOUP,
        .ip_info = &ip_info,
        .route_prio = 1, /* keep default route on the WiFi STA side */
    };
    esp_netif_config_t cfg = {
        .base = &base_cfg,
        .driver = &driver_cfg,
        .stack = &stack_cfg,
    };

    s_tap_netif = esp_netif_new(&cfg);
    if (!s_tap_netif) {
        ESP_LOGE(TAG, "esp_netif_new(tap) failed");
        return;
    }
    esp_netif_attach(s_tap_netif, driver_cfg.handle);
    serial_io_set_netif(s_tap_netif);

    if (esp_netif_napt_enable(s_tap_netif) != ESP_OK) {
        ESP_LOGE(TAG, "NAPT enable failed");
    } else {
        ESP_LOGI(TAG, "serial TAP up: board 10.0.0.1, NAT enabled");
    }
}

void app_main(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    s_wifi_events = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    setup_serial_tap();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, &event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, &event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));

    s_have_creds = load_creds();
    if (!s_have_creds) {
        ESP_LOGW(TAG, "no WiFi credentials stored - send 'wifi <ssid> <password>' on serial");
    }

    ESP_ERROR_CHECK(esp_wifi_start());

    printf("esp32c3-pc-bridge firmware v0.2\n");
    printf("commands: wifi <ssid> <pass> | forget | scan | status | help\n");
}
