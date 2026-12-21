#pragma once
#include <stdbool.h>

#define APPS 20
// Applications that sent notifications, and whether they may appear. Kept in flash.
typedef struct { char id[48], name[24]; bool on; } app_t;

void apps_load(void);
bool apps_find(const char *id, app_t *out);
void apps_add(const char *id, const char *name);  // a new one follows settings.new_apps
bool apps_get(int i, app_t *out);
bool apps_allow(const char *id, bool on);
