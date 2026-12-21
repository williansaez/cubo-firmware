#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

// Notifications from an iPhone over Bluetooth LE (Apple Notification Center Service).
typedef struct {
    bool known;      // an iPhone was paired before
    bool pairing;    // new iPhones are accepted now
    bool connected, ready;  // ready: the iPhone allowed the notifications
    int passkey;     // to type on the iPhone, or -1
} phone_status_t;

// Counters since the last connection, to see where notifications stop.
typedef struct { int events, fresh, old, removed, asked, bytes, delivered, timeouts, mtu, error, tries, start, step, link, asks, answer, locked; } phone_trace_t;
extern volatile phone_trace_t phone_trace;
int phone_drops(void);

esp_err_t phone_start(void);
void phone_status(phone_status_t *out);
void phone_pair(bool on);  // accepts a new iPhone for two minutes
void phone_forget(void);
