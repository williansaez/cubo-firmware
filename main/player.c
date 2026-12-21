#include "player.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "dacp.h"
#include "esp_heap_caps.h"
#include "esp_netif.h"
#include "esp_partition.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "mbedtls/md5.h"
#include "net.h"
#include "nvs.h"
#include "png.h"
#include "settings.h"
#include "words.h"

#define SIDE 240
#define LINE (SIDE * 2)
#define COVERS 64             // kept in the free 10 MB of flash, 128 KB each
#define COVER_SPACE 131072
#define DRAFT_SPACE 262144     // after the covers: files as they came, until they are decoded
#define PAUSED_REST 120000000  // paused for this long: the glass rests
#define SERVICE "_touch-able._tcp.local"
#define REMOTE "_touch-remote._tcp.local"
#define INSTANCE "00000000000000000000000000000000C0B0C0B0." REMOTE
#define HOST "cubo-remoto.local"

static SemaphoreHandle_t lock;
static music_t now;
static int64_t heard_at, paused_since;
static volatile int command, link_state;
static uint64_t guid;                 // our identity for the Music app; 0 when not paired
static uint32_t server_ip;
static uint16_t server_port;

/* ---- covers in flash ---- */

static const esp_partition_t *store;
static uint32_t cover_of[COVERS];     // which song each place holds
static int next_cover;
typedef struct { uint32_t at; bool failed; } writer_t;

static void store_row(void *ctx, int y, int w, int h, const uint8_t *p, int step) {
    writer_t *c = ctx;
    uint16_t line[SIDE] = {0};
    for (int x = 0, left = (SIDE - w) / 2; x < w; x++, p += step) line[left + x] = (p[0] & 0xF8) << 8 | (p[1] & 0xFC) << 3 | p[2] >> 3;
    c->failed |= esp_partition_write(store, c->at + (y + (SIDE - h) / 2) * LINE, line, LINE) != ESP_OK;
}

bool player_cover_lines(int cover, int y, int count, uint16_t *out) {
    return cover >= 0 && esp_partition_read(store, cover * COVER_SPACE + y * LINE, out, count * LINE) == ESP_OK;
}

static uint32_t song_key(const dacp_status_t *s) {
    uint32_t h = 5381;
    for (const char *p = s->album; *p; p++) h = h * 33 + (uint8_t)*p;
    for (const char *p = s->artist; *p; p++) h = h * 33 + (uint8_t)*p;
    for (const char *p = s->title; *p; p++) h = h * 33 + (uint8_t)*p;
    return h ? h : 1;
}

static int stored_cover(uint32_t key) {
    for (int i = 0; i < COVERS; i++) if (cover_of[i] == key) return i;
    return -1;
}

// Saves the picture's file to flash. Returns its size, or 0.
static int download_cover(unsigned session, uint32_t at, uint8_t *b, size_t room) {
    char path[96];
    size_t got;
    int saved = 0;
    snprintf(path, sizeof path, "/ctrl-int/1/nowplayingartwork?mw=240&mh=240&session-id=%u", session);
    int s = http_open(server_ip, server_port, path);
    if (s < 0) return 0;
    int size = http_head(s, 5000, NULL, 0, &got);
    if (size > 0 && size <= DRAFT_SPACE && esp_partition_erase_range(store, at, (size + 65535) & ~65535) == ESP_OK) {
        while (saved < size) {
            int n = recv(s, b, size - saved < (int)room ? size - saved : (int)room, 0);
            if (n <= 0 || esp_partition_write(store, at + saved, b, n) != ESP_OK) break;
            saved += n;
        }
    }
    close(s);
    return size > 0 && saved == size ? size : 0;
}

// Decoding takes 45 KB, so it only starts after the network has given its buffers back.
static int fetch_cover(unsigned session, uint32_t key) {
    static uint8_t b[1460];
    static unsigned draft;
    if (!store) return -1;
    unsigned drafts = (store->size - COVERS * COVER_SPACE) / DRAFT_SPACE;
    uint32_t at = COVERS * COVER_SPACE + (draft == 0 ? esp_random() : draft + 1) % drafts * DRAFT_SPACE;  // takes turns, to spread the wear
    draft = (at - COVERS * COVER_SPACE) / DRAFT_SPACE + drafts;
    int size = download_cover(session, at, b, sizeof b), place = next_cover, result = 0;
    writer_t w = {place * COVER_SPACE, false};
    if (!size) return -1;
    vTaskDelay(pdMS_TO_TICKS(150));
    if (heap_caps_get_free_size(MALLOC_CAP_8BIT) < 60000 || heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) < 33000) return -1;
    cover_of[place] = 0;
    png_t *png = esp_partition_erase_range(store, w.at, COVER_SPACE) == ESP_OK ? png_open(store_row, &w) : NULL;
    for (int i = 0; png && !result && i < size; i += sizeof b) {
        int n = size - i < (int)sizeof b ? size - i : (int)sizeof b;
        result = esp_partition_read(store, at + i, b, n) == ESP_OK ? png_feed(png, b, n) : -1;
    }
    png_close(png);
    if (result != 1 || w.failed) return -1;
    cover_of[place] = key;
    next_cover = (place + 1) % COVERS;
    return place;
}

/* ---- finding computers and being found (multicast DNS) ---- */

static volatile int64_t pair_until;
static volatile int code = -1, wrong;
static uint8_t pair_key[8];

static uint8_t *put_name(uint8_t *p, const char *name) {
    while (*name) {
        size_t n = strcspn(name, ".");
        *p++ = n;
        memcpy(p, name, n);
        p += n, name += n + (name[n] == '.');
    }
    *p++ = 0;
    return p;
}

static uint8_t *put_record(uint8_t *p, const char *name, int type, int ttl, const uint8_t *data, int n) {
    p = put_name(p, name);
    const uint8_t head[] = {0, type, type == 12 ? 0 : 0x80, 1, 0, 0, ttl >> 8, ttl, n >> 8, n};
    memcpy(p, head, sizeof head);
    memcpy(p + sizeof head, data, n);
    return p + sizeof head + n;
}

static void send_all(int s, const uint8_t *b, int n) {
    struct sockaddr_in all = {.sin_family = AF_INET, .sin_port = htons(5353), .sin_addr.s_addr = PP_HTONL(LWIP_MAKEU32(224, 0, 0, 251))};
    sendto(s, b, n, 0, (struct sockaddr *)&all, sizeof all);
}

static void announce(int s, uint32_t ip, int ttl) {
    static uint8_t b[640];
    uint8_t d[160], *p = b + 12, *q;
    char key[24];
    memset(b, 0, 12);
    b[2] = 0x84, b[7] = 4;
    q = put_name(d, INSTANCE);
    p = put_record(p, REMOTE, 12, ttl, d, q - d);
    memcpy(d, (uint8_t[]){0, 0, 0, 0, 0, 80}, 6);
    q = put_name(d + 6, HOST);
    p = put_record(p, INSTANCE, 33, ttl, d, q - d);
    snprintf(key, sizeof key, "Pair=%02X%02X%02X%02X%02X%02X%02X%02X", pair_key[0], pair_key[1], pair_key[2], pair_key[3], pair_key[4], pair_key[5], pair_key[6], pair_key[7]);
    const char *facts[] = {"txtvers=1", "DvNm=Cubo", "RemV=10000", "DvTy=iPod", "RemN=Remote", key};
    q = d;
    for (int i = 0; i < 6; i++) {
        int n = strlen(facts[i]);
        *q++ = n;
        memcpy(q, facts[i], n);
        q += n;
    }
    p = put_record(p, INSTANCE, 16, ttl, d, q - d);
    p = put_record(p, HOST, 1, ttl, (uint8_t *)&ip, 4);
    send_all(s, b, p - b);
}

static void ask_for_computers(int s) {
    uint8_t b[64] = {0}, *p;
    b[5] = 1;
    p = put_name(b + 12, SERVICE);
    memcpy(p, (uint8_t[]){0, 12, 0, 1}, 4);
    send_all(s, b, p + 4 - b);
}

// Reads a possibly compressed name. Returns the offset after it, or -1.
static int get_name(const uint8_t *b, int n, int at, char *out, int room) {
    int end = -1, used = 0;
    for (int jumps = 0; at < n;) {
        int c = b[at++];
        if (!c) {
            out[used ? used - 1 : 0] = 0;
            return end >= 0 ? end : at;
        }
        if (c >= 0xC0) {
            if (at >= n || ++jumps > 8) return -1;
            if (end < 0) end = at + 1;
            at = (c & 0x3F) << 8 | b[at];
            continue;
        }
        if (at + c > n || used + c + 1 >= room) return -1;
        memcpy(out + used, b + at, c);
        used += c, at += c;
        out[used++] = '.';
    }
    return -1;
}

// The port of a Music app announced in this packet, or 0. Tells also whether somebody looks for remotes.
static int read_packet(const uint8_t *b, int n, bool *asked) {
    char name[180];
    int at = 12, tail = strlen(SERVICE);
    if (n < 12) return 0;
    for (int i = b[4] << 8 | b[5]; i > 0; i--) {
        if ((at = get_name(b, n, at, name, sizeof name)) < 0) return 0;
        at += 4;
        if (!(b[2] & 0x80) && !strcasecmp(name, REMOTE)) *asked = true;
    }
    if (!(b[2] & 0x80)) return 0;
    for (int i = (b[6] << 8 | b[7]) + (b[8] << 8 | b[9]) + (b[10] << 8 | b[11]); i > 0; i--) {
        if ((at = get_name(b, n, at, name, sizeof name)) < 0 || at + 10 > n) return 0;
        int type = b[at] << 8 | b[at + 1], size = b[at + 8] << 8 | b[at + 9], len = strlen(name);
        bool alive = b[at + 4] | b[at + 5] | b[at + 6] | b[at + 7];
        at += 10;
        if (at + size > n) return 0;
        if (type == 33 && size > 6 && alive && len > tail && !strcasecmp(name + len - tail, SERVICE)) return b[at + 4] << 8 | b[at + 5];
        at += size;
    }
    return 0;
}

static int open_mdns(uint32_t ip) {
    int s = socket(AF_INET, SOCK_DGRAM, 0), one = 1;
    struct sockaddr_in me = {.sin_family = AF_INET, .sin_port = htons(5353), .sin_addr.s_addr = htonl(INADDR_ANY)};
    struct ip_mreq group = {.imr_multiaddr.s_addr = PP_HTONL(LWIP_MAKEU32(224, 0, 0, 251)), .imr_interface.s_addr = ip};
    uint8_t ttl = 255;
    struct in_addr from = {.s_addr = ip};
    struct timeval wait = {0, 300000};
    if (s < 0) return -1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (bind(s, (struct sockaddr *)&me, sizeof me) || setsockopt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP, &group, sizeof group)) {
        close(s);
        return -1;
    }
    setsockopt(s, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof ttl);
    setsockopt(s, IPPROTO_IP, IP_MULTICAST_IF, &from, sizeof from);
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
    return s;
}

static uint8_t body[1536];

static bool login(uint32_t ip, uint16_t port, unsigned *session) {
    char path[64];
    snprintf(path, sizeof path, "/login?pairing-guid=0x%08lX%08lX", (unsigned long)(guid >> 32), (unsigned long)guid);
    int n = http_get(ip, port, path, body, sizeof body);
    return n > 0 && dacp_number(body, n, "mlid", session);
}

static bool is_pairing(void) { return esp_timer_get_time() < pair_until; }

// Looks for the paired computer for some seconds.
static bool search(uint32_t ip, unsigned *session) {
    int s = open_mdns(ip);
    bool found = false;
    uint32_t tried[4] = {0};
    int count = 0;
    if (s < 0) return false;
    for (int64_t start = esp_timer_get_time(), asked_at = 0; !found && !is_pairing() && esp_timer_get_time() - start < 6000000;) {
        struct sockaddr_in who;
        socklen_t len = sizeof who;
        bool asked = false;
        if (esp_timer_get_time() - asked_at > 2000000) ask_for_computers(s), asked_at = esp_timer_get_time();
        int n = recvfrom(s, body, sizeof body, 0, (struct sockaddr *)&who, &len), port = n > 0 ? read_packet(body, n, &asked) : 0;
        bool known = false;
        for (int i = 0; i < count; i++) known |= tried[i] == (who.sin_addr.s_addr ^ port);
        if (!port || known || count == 4) continue;
        tried[count++] = who.sin_addr.s_addr ^ port;
        if (login(who.sin_addr.s_addr, port, session)) server_ip = who.sin_addr.s_addr, server_port = port, found = true;
    }
    close(s);
    return found;
}

static void wait_for_pairing(uint32_t ip) {
    int s = open_mdns(ip);
    int64_t said_at = 0;
    if (s < 0) return;
    while (is_pairing()) {
        struct sockaddr_in who;
        socklen_t len = sizeof who;
        bool asked = false;
        int n = recvfrom(s, body, sizeof body, 0, (struct sockaddr *)&who, &len);
        if (n > 0) read_packet(body, n, &asked);
        if (asked || esp_timer_get_time() - said_at > 3000000) announce(s, ip, 120), said_at = esp_timer_get_time();
    }
    announce(s, ip, 0);  // takes the cube off the Music app's list
    close(s);
    code = -1;
}

/* ---- following the player ---- */

static void take(const dacp_status_t *s, bool fresh, int cover) {
    xSemaphoreTake(lock, portMAX_DELAY);
    bool playing = s->state == 4;
    if (!playing && (now.playing || !now.on)) paused_since = esp_timer_get_time();
    if (playing != now.playing || fresh || cover != now.cover) now.serial++;
    now.on = s->state != 2 && s->title[0];
    now.playing = playing;
    now.duration = s->total_ms / 1000.0f;
    now.position = s->total_ms > s->left_ms ? (s->total_ms - s->left_ms) / 1000.0f : 0;
    now.cover = cover;
    strcpy(now.title, s->title);
    strcpy(now.artist, s->artist);
    heard_at = esp_timer_get_time();
    xSemaphoreGive(lock);
}

static void obey(unsigned session) {
    static const char *const words[] = {"", "playpause", "nextitem", "previtem"};
    char path[80];
    int c = command;
    command = 0;
    if (c < 1 || c > 3) return;
    snprintf(path, sizeof path, "/ctrl-int/1/%s?session-id=%u", words[c], session);
    int s = http_open(server_ip, server_port, path);
    size_t got;
    if (s >= 0) http_head(s, 3000, NULL, 0, &got), close(s);
}

// Stays in contact until something fails.
static void follow(unsigned session) {
    unsigned revision = 1;
    uint32_t song = 0;
    int cover = -1, tries = 0;
    bool words_due = false;
    dacp_status_t st;
    while (guid && !is_pairing()) {
        char path[96];
        snprintf(path, sizeof path, "/ctrl-int/1/playstatusupdate?revision-number=%u&session-id=%u", revision, session);
        int s = http_open(server_ip, server_port, path);
        if (s < 0) return;
        bool ready = false;
        int64_t start = esp_timer_get_time();
        int64_t next_try = start + 1500000;
        // The answer only comes when something changes. Meanwhile: touches, and covers that were late.
        while (!ready && guid && !is_pairing() && esp_timer_get_time() - start < 60000000) {
            fd_set f;
            struct timeval t = {0, 150000};
            FD_ZERO(&f); FD_SET(s, &f);
            ready = select(s + 1, &f, NULL, NULL, &t) == 1;
            if (command) obey(session);
            // One heavy thing at a time: the lyrics come after the cover, once the song has settled.
            if (!ready && words_due && settings.words && esp_timer_get_time() - start > 700000) {
                words_due = false;
                words_fetch(st.title, st.artist, st.total_ms / 1000);
            }
            if (!ready && song && cover < 0 && tries < 4 && esp_timer_get_time() > next_try) {
                tries++;
                next_try = esp_timer_get_time() + 4000000;
                if ((cover = fetch_cover(session, song)) >= 0) {
                    xSemaphoreTake(lock, portMAX_DELAY);
                    now.cover = cover, now.serial++;
                    xSemaphoreGive(lock);
                }
            }
        }
        if (!ready) {  // a quiet minute: ask for everything again, which also shows that the computer is still there
            close(s);
            revision = 1;
            continue;
        }
        size_t got;
        int n = http_head(s, 3000, NULL, 0, &got);
        for (int k; n > 0 && n <= (int)sizeof body && (int)got < n; got += k)
            if ((k = recv(s, body + got, n - got, 0)) <= 0) n = -1;
        close(s);
        if (n <= 0 || n > (int)sizeof body || !dacp_status(body, n, &st)) return;
        revision = st.revision;
        uint32_t key = st.title[0] ? song_key(&st) : 0;
        bool fresh = key != song;
        if (fresh) words_clear(), words_due = key != 0, song = key, tries = 0, cover = key ? stored_cover(key) : -1;
        take(&st, fresh, cover);
        if (fresh && key && cover < 0 && st.state != 2) {
            tries++;
            if ((cover = fetch_cover(session, key)) >= 0) take(&st, false, cover);
        }
    }
}

static void player_task(void *a) {
    for (;; vTaskDelay(pdMS_TO_TICKS(400))) {
        net_status_t n;
        unsigned session;
        net_status(&n);
        if (!n.online) continue;
        uint32_t ip = inet_addr(n.ip);
        if (is_pairing()) {
            wait_for_pairing(ip);
        } else if (guid) {
            link_state = PLAYER_SEARCHING;
            if ((server_ip && login(server_ip, server_port, &session)) || search(ip, &session)) {
                link_state = PLAYER_LINKED;
                follow(session);
            } else {
                server_ip = 0;
                for (int i = 0; i < 25 && !is_pairing(); i++) vTaskDelay(pdMS_TO_TICKS(200));
            }
        }
        xSemaphoreTake(lock, portMAX_DELAY);
        if (now.on) now.on = false, now.serial++;
        xSemaphoreGive(lock);
        words_clear();
        link_state = guid ? PLAYER_SEARCHING : PLAYER_NONE;
    }
}

/* ---- for the others ---- */

static void save_guid(void) {
    nvs_handle_t h;
    if (nvs_open("cubo", NVS_READWRITE, &h) != ESP_OK) return;
    if (nvs_set_u64(h, "player", guid) == ESP_OK) nvs_commit(h);
    nvs_close(h);
}

esp_err_t player_start(void) {
    nvs_handle_t h;
    lock = xSemaphoreCreateMutex();
    words_init();
    now.cover = -1;
    store = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, NULL);
    if (store && store->size < COVERS * COVER_SPACE + 2 * DRAFT_SPACE) store = NULL;
    next_cover = esp_random() % COVERS;  // spreads the wear between restarts
    if (nvs_open("cubo", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u64(h, "player", &guid);
        nvs_close(h);
    }
    return lock && xTaskCreate(player_task, "player", 6656, NULL, 2, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

void player_get(music_t *out) {
    xSemaphoreTake(lock, portMAX_DELAY);
    int64_t t = esp_timer_get_time();
    *out = now;
    if (out->playing) out->position += (t - heard_at) / 1e6f;
    if (!now.playing && t - paused_since > PAUSED_REST) out->on = false;
    xSemaphoreGive(lock);
}

int player_link(void) { return link_state; }

void player_command(int c) { command = c; }

void player_pair(bool on) {
    if (on) {
        esp_fill_random(pair_key, sizeof pair_key);
        code = esp_random() % 10000;
        wrong = 0;
    }
    pair_until = on ? esp_timer_get_time() + 300000000LL : 0;
}

int player_code(void) { return is_pairing() ? code : -1; }

bool player_paired(const char *proof, uint8_t answer[8]) {
    char b[25], hex[33];
    uint8_t sum[16];
    int c = code;
    if (!is_pairing() || c < 0) return false;
    for (int i = 0; i < 8; i++) sprintf(b + i * 2, "%02X", pair_key[i]);
    for (int i = 0, d = 1000; i < 4; i++, d /= 10) b[16 + i * 2] = '0' + c / d % 10, b[17 + i * 2] = 0;
    mbedtls_md5((uint8_t *)b, 24, sum);
    for (int i = 0; i < 16; i++) sprintf(hex + i * 2, "%02X", sum[i]);
    if (strcasecmp(proof, hex)) {
        if (++wrong >= 5) pair_until = 0;  // four digits do not stand much guessing
        return false;
    }
    guid = (uint64_t)esp_random() << 32 | esp_random();
    for (int i = 0; i < 8; i++) answer[i] = guid >> (56 - 8 * i);
    save_guid();
    server_ip = 0;
    pair_until = 0;
    return true;
}

void player_forget(void) {
    guid = 0;
    save_guid();
}
