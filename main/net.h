#pragma once
#include <stdbool.h>
#include "esp_err.h"

typedef struct {
    bool online, setup;   // setup: the cube's own network is on
    bool phone;           // someone joined it
    bool trying, failed;  // progress of a network chosen in the setup page
    int signal;
    char ssid[33], ip[16];
} net_status_t;

esp_err_t net_start(void (*on_online)(void));
void net_status(net_status_t *out);
void net_open_setup(void);  // turns the cube's own network on by request
int net_slot(void);          // which stored network worked last
void net_retry(void);       // the stored networks changed: try them again
