#include "dacp.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#ifdef ESP_PLATFORM
#include "lwip/sockets.h"
#else
#include <arpa/inet.h>
#include <sys/select.h>
#include <sys/socket.h>
#endif
#include "notices.h"

static uint32_t be(const uint8_t *b, size_t n) {
    uint32_t v = 0;
    for (size_t i = 0; i < n && i < 4; i++) v = v << 8 | b[i];
    return v;
}

bool dacp_find(const uint8_t *b, size_t n, const char *tag, const uint8_t **value, size_t *len) {
    for (size_t i = 0; i + 8 <= n;) {
        size_t size = be(b + i + 4, 4);
        if (size > n - i - 8) return false;
        if (!memcmp(b + i, tag, 4)) {
            *value = b + i + 8, *len = size;
            return true;
        }
        bool container = !memcmp(b + i, "cmst", 4) || !memcmp(b + i, "mlog", 4);
        i += 8 + (container ? 0 : size);
    }
    return false;
}

bool dacp_number(const uint8_t *b, size_t n, const char *tag, unsigned *out) {
    const uint8_t *v;
    size_t len;
    if (!dacp_find(b, n, tag, &v, &len) || len > 4) return false;
    *out = be(v, len);
    return true;
}

bool dacp_status(const uint8_t *b, size_t n, dacp_status_t *s) {
    unsigned state = 2;
    const uint8_t *v;
    size_t len;
    memset(s, 0, sizeof *s);
    if (!dacp_number(b, n, "cmsr", &s->revision)) return false;
    dacp_number(b, n, "caps", &state);
    dacp_number(b, n, "cant", &s->left_ms);
    dacp_number(b, n, "cast", &s->total_ms);
    s->state = state;
    if (dacp_find(b, n, "cann", &v, &len)) notices_clean(s->title, sizeof s->title, v, len);
    if (dacp_find(b, n, "cana", &v, &len)) notices_clean(s->artist, sizeof s->artist, v, len);
    if (dacp_find(b, n, "canl", &v, &len)) notices_clean(s->album, sizeof s->album, v, len);
    return true;
}

int http_open(uint32_t ip, uint16_t port, const char *path) {
    char r[260];
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = ip};
    int s = socket(AF_INET, SOCK_STREAM, 0), one = 1, error = 0;
    socklen_t len = sizeof error;
    if (s < 0) return -1;
    int flags = fcntl(s, F_GETFL, 0);
    fcntl(s, F_SETFL, flags | O_NONBLOCK);  // a sleeping computer must not hold us for a minute
    fd_set w;
    FD_ZERO(&w); FD_SET(s, &w);
    struct timeval t = {3, 0};
    bool ok = connect(s, (struct sockaddr *)&a, sizeof a) == 0 || (errno == EINPROGRESS && select(s + 1, NULL, &w, NULL, &t) == 1);
    ok = ok && getsockopt(s, SOL_SOCKET, SO_ERROR, &error, &len) == 0 && !error;
    fcntl(s, F_SETFL, flags);
    setsockopt(s, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof one);
    struct timeval limit = {5, 0};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
    int n = snprintf(r, sizeof r, "GET %s HTTP/1.1\r\nHost: cubo\r\nViewer-Only-Client: 1\r\nConnection: close\r\n\r\n", path);
    if (ok && n < (int)sizeof r && send(s, r, n, 0) == n) return s;
    close(s);
    return -1;
}

int http_head(int s, int timeout_ms, uint8_t *rest, size_t room, size_t *got) {
    char line[160];
    size_t n = 0;
    int length = -1, status = 0;
    fd_set f;
    FD_ZERO(&f); FD_SET(s, &f);
    struct timeval t = {timeout_ms / 1000, timeout_ms % 1000 * 1000};
    if (timeout_ms && select(s + 1, &f, NULL, NULL, &t) != 1) return -1;
    (void)rest, (void)room;
    *got = 0;
    for (char c; recv(s, &c, 1, 0) == 1;) {
        if (c != '\n') {
            if (c != '\r' && n < sizeof line - 1) line[n++] = c;
            continue;
        }
        line[n] = 0;
        if (!n) return status == 200 && length >= 0 ? length : -1;
        if (!status) status = n > 9 ? atoi(line + 9) : -1;
        if (!strncasecmp(line, "Content-Length:", 15)) length = atoi(line + 15);
        n = 0;
    }
    return -1;
}

int http_get(uint32_t ip, uint16_t port, const char *path, uint8_t *out, size_t room) {
    size_t got = 0;
    int s = http_open(ip, port, path);
    if (s < 0) return -1;
    int n = http_head(s, 5000, NULL, 0, &got);
    if (n > (int)room) n = -1;
    for (int k; n >= 0 && (int)got < n; got += k)
        if ((k = recv(s, out + got, n - got, 0)) <= 0) n = -1;
    close(s);
    return n;
}
