#include "net.h"
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "nvs_flash.h"

static const char *TAG = "net";
#define GOT_IP_BIT BIT0

static EventGroupHandle_t s_ev;
static char s_ssid[33];
static bool s_started;

static void wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        s_started = true;
        if (s_ssid[0]) esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        xEventGroupClearBits(s_ev, GOT_IP_BIT);
        if (s_ssid[0]) esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = data;
        printf("NET_WIFI_OK ssid=%s ip=" IPSTR "\n", s_ssid, IP2STR(&e->ip_info.ip));
        xEventGroupSetBits(s_ev, GOT_IP_BIT);
    }
}

esp_err_t net_start(void)
{
    s_ev = xEventGroupCreate();
    ESP_RETURN_ON_FALSE(s_ev, ESP_ERR_NO_MEM, TAG, "ev");
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_RETURN_ON_ERROR(nvs_flash_erase(), TAG, "nvs erase");
        err = nvs_flash_init();
    }
    ESP_RETURN_ON_ERROR(err, TAG, "nvs");
    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "netif");
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(), TAG, "event loop");
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&init), TAG, "wifi init");
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event, NULL);
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "mode");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "start");
    esp_wifi_set_ps(WIFI_PS_NONE);
    return ESP_OK;
}

void net_use(const char *ssid, const char *pass)
{
    if (!strcmp(ssid, s_ssid)) return;
    wifi_config_t c = { 0 };
    strlcpy((char *)c.sta.ssid, ssid, sizeof c.sta.ssid);
    strlcpy((char *)c.sta.password, pass, sizeof c.sta.password);
    c.sta.threshold.authmode = pass[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    ESP_LOGI(TAG, "switching to WiFi %s", ssid);
    const bool was_connecting = s_ssid[0] != '\0';
    strlcpy(s_ssid, ssid, sizeof s_ssid);
    xEventGroupClearBits(s_ev, GOT_IP_BIT);
    esp_wifi_set_config(WIFI_IF_STA, &c);
    if (!s_started) return;
    if (!was_connecting || esp_wifi_disconnect() != ESP_OK) esp_wifi_connect();
}

bool net_has_ip(void) { return xEventGroupGetBits(s_ev) & GOT_IP_BIT; }

bool net_wait_ip(int ms)
{
    return xEventGroupWaitBits(s_ev, GOT_IP_BIT, pdFALSE, pdTRUE, pdMS_TO_TICKS(ms)) & GOT_IP_BIT;
}

bool net_rssi(int *rssi)
{
    wifi_ap_record_t ap;
    if (!net_has_ip() || esp_wifi_sta_get_ap_info(&ap) != ESP_OK) return false;
    *rssi = ap.rssi;
    return true;
}

const char *net_ssid(void) { return s_ssid; }
