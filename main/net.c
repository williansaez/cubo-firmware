// Wi-Fi: connects to the stored networks; without them, opens the cube's own network for setup.
#include "net.h"
#include <string.h>
#include "esp_check.h"
#include "esp_event.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "secret.h"
#include "settings.h"

#define SETUP_AFTER_BOOT 20    // seconds without a network before setup opens
#define SETUP_AFTER_LOSS 90    // the same, once it had been online: routers restart
#define SETUP_STAYS 8          // the page needs a moment to show that it worked

static const char *TAG = "net";
static void (*online_cb)(void);
static volatile bool online, connecting, setup, failed, want_setup, want_retry, chosen;
static volatile int phones, slot;
static char ip[16], ssid[33];
static esp_netif_t *sta;

static int64_t seconds(void) { return esp_timer_get_time() / 1000000; }

static void on_event(void *a, esp_event_base_t base, int32_t id, void *data) {
    if (base == IP_EVENT) {
        snprintf(ip, sizeof ip, IPSTR, IP2STR(&((ip_event_got_ip_t *)data)->ip_info.ip));
        online = true;
        connecting = failed = false;
    } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
        online = connecting = false;
    } else if (id == WIFI_EVENT_AP_STACONNECTED) {
        phones++;
    } else if (id == WIFI_EVENT_AP_STADISCONNECTED && phones > 0) {
        phones--;
    }
}

// Answers every name with the cube's address, so phones open the setup page by themselves.
static void dns_task(void *a) {
    struct sockaddr_in me = {.sin_family = AF_INET, .sin_port = htons(53), .sin_addr.s_addr = htonl(INADDR_ANY)}, who;
    static uint8_t b[512];
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0 || bind(s, (struct sockaddr *)&me, sizeof me) < 0) vTaskDelete(NULL);
    for (;;) {
        socklen_t len = sizeof who;
        int n = recvfrom(s, b, sizeof b - 16, 0, (struct sockaddr *)&who, &len);
        if (!setup || n < 17 || b[2] & 0x80 || b[4] || b[5] != 1) continue;  // one question only
        int q = 12;
        while (q < n && b[q]) q += b[q] + 1;
        q += 5;
        if (q > n) continue;
        bool ipv4 = b[q - 4] == 0 && b[q - 3] == 1;
        b[2] = 0x84, b[3] = 0, b[6] = 0, b[7] = ipv4;
        memset(b + 8, 0, 4);
        if (ipv4) {
            static const uint8_t answer[] = {0xC0, 12, 0, 1, 0, 1, 0, 0, 0, 10, 0, 4, 192, 168, 4, 1};
            memcpy(b + q, answer, sizeof answer);
            q += sizeof answer;
        }
        sendto(s, b, q, 0, (struct sockaddr *)&who, len);
    }
}

static void open_setup(void) {
    wifi_config_t ap = {.ap = {.ssid = "Cubo", .password = AP_PASS, .authmode = WIFI_AUTH_WPA2_PSK, .max_connection = 2}};
    phones = 0;
    if (esp_wifi_set_mode(WIFI_MODE_APSTA) == ESP_OK && esp_wifi_set_config(WIFI_IF_AP, &ap) == ESP_OK) setup = true;
}

static void net_task(void *a) {
    int64_t since = seconds(), next = 0, on_since = 0, choice_at = 0;
    int limit = SETUP_AFTER_BOOT, turn = 0, trying_slot = 0;
    bool was_online = false, by_hand = false;
    network_t nets[2];
    int n = networks_get(nets);
    for (;; vTaskDelay(pdMS_TO_TICKS(200))) {
        int64_t t = seconds();
        if (want_retry) {
            want_retry = false;
            n = networks_get(nets);
            if (online && !setup) {  // kept for when the current network goes away
                slot = n - 1;
                continue;
            }
            turn = 0, next = t + 1, choice_at = t;  // the page gets its answer before the radio changes channel
            chosen = true, failed = false, by_hand = false;
            esp_wifi_disconnect();
        }
        if (want_setup) {
            want_setup = false;
            by_hand = true;
            if (!setup) open_setup();
        }
        if (online) {
            if (!was_online) {
                on_since = t, chosen = false, slot = trying_slot;
                online_cb();  // here, and not in the event: it writes to flash, and the event task has little stack
            }
            was_online = true;
            limit = SETUP_AFTER_LOSS;
            since = t;
            if (setup && !by_hand && t - on_since > SETUP_STAYS && esp_wifi_set_mode(WIFI_MODE_STA) == ESP_OK) setup = false;
            if (setup && by_hand && t - on_since > 300 && !phones && esp_wifi_set_mode(WIFI_MODE_STA) == ESP_OK) setup = by_hand = false;
            continue;
        }
        if (was_online) since = t, was_online = false, next = t + 1, turn = 0;
        if (!setup && (!n || t - since > limit)) open_setup();
        if (chosen && t - choice_at > 25) chosen = false, failed = true;
        // Searching makes the cube's own network stutter, so it waits while a phone is using it.
        if (n && !connecting && t >= next && (chosen || !phones)) {
            wifi_config_t c = {0};
            memcpy(c.sta.ssid, nets[turn].ssid, strlen(nets[turn].ssid));
            memcpy(c.sta.password, nets[turn].pass, strlen(nets[turn].pass));
            strcpy(ssid, nets[turn].ssid);
            trying_slot = turn;
            connecting = esp_wifi_set_config(WIFI_IF_STA, &c) == ESP_OK && esp_wifi_connect() == ESP_OK;
            if (n > 1 && !chosen) turn ^= 1;
            next = t + (chosen ? 3 : setup ? 30 : 6);
        }
    }
}

esp_err_t net_start(void (*on_online)(void)) {
    online_cb = on_online;
    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "netif");
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(), TAG, "loop");
    sta = esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();
    esp_netif_set_hostname(sta, "cubo");
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&cfg), TAG, "wifi");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL), TAG, "events");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL), TAG, "events");
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), TAG, "storage");
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "mode");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "start");
    esp_wifi_set_ps(WIFI_PS_MIN_MODEM);  // required while Bluetooth shares the antenna
    esp_sntp_config_t time = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    esp_netif_sntp_init(&time);
    if (xTaskCreate(dns_task, "dns", 2048, NULL, 2, NULL) != pdPASS || xTaskCreate(net_task, "net", 4096, NULL, 3, NULL) != pdPASS) return ESP_ERR_NO_MEM;
    return ESP_OK;
}

void net_status(net_status_t *s) {
    wifi_ap_record_t r;
    *s = (net_status_t){.online = online, .setup = setup, .phone = phones > 0, .trying = chosen, .failed = failed};
    strcpy(s->ssid, ssid);
    if (online) strcpy(s->ip, ip);
    if (online && esp_wifi_sta_get_ap_info(&r) == ESP_OK) s->signal = r.rssi;
}

int net_slot(void) { return slot; }

void net_open_setup(void) { want_setup = true; }

void net_retry(void) { want_retry = true; }
