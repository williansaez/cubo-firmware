#include "apps.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "settings.h"

static app_t list[APPS];
static int count;
static SemaphoreHandle_t lock;

static int find(const char *id) {  // long identifiers are stored cut
    for (int i = 0; i < count; i++) if (!strncmp(list[i].id, id, sizeof list[i].id - 1)) return i;
    return -1;
}

static void save(void) {
    nvs_handle_t h;
    if (nvs_open("cubo", NVS_READWRITE, &h) != ESP_OK) return;
    if (nvs_set_blob(h, "apps", list, count * sizeof *list) == ESP_OK) nvs_commit(h);
    nvs_close(h);
}

void apps_load(void) {
    nvs_handle_t h;
    size_t n = sizeof list;
    lock = xSemaphoreCreateMutex();
    if (nvs_open("cubo", NVS_READONLY, &h) != ESP_OK) return;
    if (nvs_get_blob(h, "apps", list, &n) == ESP_OK && n % sizeof *list == 0) count = n / sizeof *list;
    nvs_close(h);
}

bool apps_get(int i, app_t *out) {
    xSemaphoreTake(lock, portMAX_DELAY);
    bool ok = i >= 0 && i < count;
    if (ok) *out = list[i];
    xSemaphoreGive(lock);
    return ok;
}

bool apps_find(const char *id, app_t *out) {
    xSemaphoreTake(lock, portMAX_DELAY);
    int i = find(id);
    if (i >= 0) *out = list[i];
    xSemaphoreGive(lock);
    return i >= 0;
}

void apps_add(const char *id, const char *name) {
    xSemaphoreTake(lock, portMAX_DELAY);
    if (find(id) < 0) {
        int drop = 0;
        // When full, the oldest entry that holds no choice of the person makes room.
        while (count == APPS && drop < count && list[drop].on != settings.new_apps) drop++;
        if (count == APPS && drop < count) memmove(&list[drop], &list[drop + 1], (--count - drop) * sizeof *list);
        if (count < APPS) {
            app_t *a = &list[count++];
            memset(a, 0, sizeof *a);
            strlcpy(a->id, id, sizeof a->id);
            strlcpy(a->name, name, sizeof a->name);
            a->on = settings.new_apps;
            save();
        }
    }
    xSemaphoreGive(lock);
}

bool apps_allow(const char *id, bool on) {
    xSemaphoreTake(lock, portMAX_DELAY);
    int i = find(id);
    if (i >= 0 && list[i].on != on) list[i].on = on, save();
    xSemaphoreGive(lock);
    return i >= 0;
}
