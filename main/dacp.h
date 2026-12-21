#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The Music app's remote control protocol, over plain HTTP.
typedef struct {
    int state;  // 2 stopped, 3 paused, 4 playing
    unsigned revision, left_ms, total_ms;
    char title[96], artist[72], album[72];
} dacp_status_t;

bool dacp_find(const uint8_t *b, size_t n, const char *tag, const uint8_t **value, size_t *len);  // looks inside containers
bool dacp_number(const uint8_t *b, size_t n, const char *tag, unsigned *out);
bool dacp_status(const uint8_t *b, size_t n, dacp_status_t *out);

int http_open(uint32_t ip, uint16_t port, const char *path);  // sends the request; a socket, or -1
// Reads the headers. Returns the body's length, or -1; what already came of the body goes to `rest`.
int http_head(int s, int timeout_ms, uint8_t *rest, size_t room, size_t *got);
int http_get(uint32_t ip, uint16_t port, const char *path, uint8_t *out, size_t room);  // small bodies; length, or -1
