#include "guard.h"
#include <string.h>
#include "esp_app_desc.h"
#include "esp_ota_ops.h"
#include "nvs.h"

static volatile bool confirmed;

void guard_begin(void) {
    const esp_partition_t *prev = esp_ota_get_next_update_partition(NULL);
    if (prev) esp_ota_set_boot_partition(prev);
}

void guard_load(void) {
    uint8_t ok[32];
    size_t n = sizeof ok;
    nvs_handle_t h;
    if (nvs_open("cubo", NVS_READONLY, &h) != ESP_OK) return;
    confirmed = nvs_get_blob(h, "ok", ok, &n) == ESP_OK && n == 32 && !memcmp(ok, esp_app_get_description()->app_elf_sha256, 32);
    nvs_close(h);
    if (confirmed) esp_ota_set_boot_partition(esp_ota_get_running_partition());
}

void guard_confirm(void) {
    nvs_handle_t h;
    if (confirmed || esp_ota_set_boot_partition(esp_ota_get_running_partition()) != ESP_OK || nvs_open("cubo", NVS_READWRITE, &h) != ESP_OK) return;
    if (nvs_set_blob(h, "ok", esp_app_get_description()->app_elf_sha256, 32) == ESP_OK && nvs_commit(h) == ESP_OK) confirmed = true;
    nvs_close(h);
}

bool guard_confirmed(void) { return confirmed; }
