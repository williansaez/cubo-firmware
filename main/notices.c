#include "notices.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static notice_t list[NOTICES];
static volatile int count;
static volatile unsigned serial;
static SemaphoreHandle_t lock;

void notices_init(void) { lock = xSemaphoreCreateMutex(); }

static int find(uint32_t uid) {
    for (int i = 0; i < count; i++) if (list[i].uid == uid) return i;
    return -1;
}

static void drop(int i) {
    count--;
    memmove(&list[i], &list[i + 1], (count - i) * sizeof *list);
}

void notices_add(const notice_t *n) {
    xSemaphoreTake(lock, portMAX_DELAY);
    int old = find(n->uid);
    if (old >= 0) drop(old);
    if (count == NOTICES) count--;
    memmove(&list[1], &list[0], count * sizeof *list);
    list[0] = *n;
    count++;
    serial++;
    xSemaphoreGive(lock);
}

void notices_remove(uint32_t uid) {
    xSemaphoreTake(lock, portMAX_DELAY);
    int i = find(uid);
    if (i >= 0) drop(i);
    xSemaphoreGive(lock);
}

void notices_clear(void) {
    xSemaphoreTake(lock, portMAX_DELAY);
    count = 0;
    xSemaphoreGive(lock);
}

int notices_count(void) { return count; }

bool notices_get(int i, notice_t *out) {
    xSemaphoreTake(lock, portMAX_DELAY);
    bool ok = i >= 0 && i < count;
    if (ok) *out = list[i];
    xSemaphoreGive(lock);
    return ok;
}

bool notices_has(uint32_t uid) {
    xSemaphoreTake(lock, portMAX_DELAY);
    bool ok = find(uid) >= 0;
    xSemaphoreGive(lock);
    return ok;
}

unsigned notices_serial(void) { return serial; }
