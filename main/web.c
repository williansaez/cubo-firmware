// Web panel (with password) and setup page (open, but only from the cube's own network).
#include "web.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "apps.h"
#include "display.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_ota_ops.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "guard.h"
#include "lwip/sockets.h"
#include "mbedtls/base64.h"
#include "net.h"
#include "notices.h"
#include "nvs.h"
#include "player.h"
#include "phone.h"
#include "settings.h"
#include "words.h"

extern const char panel_html[] asm("_binary_panel_html_start"), setup_html[] asm("_binary_setup_html_start"), login_html[] asm("_binary_login_html_start");
#define SESSIONS 6       // browsers that stay signed in; the oldest one leaves
#define TOKEN 33         // 32 letters and the final zero
#define MAX_FAILURES 5
#define LOCK_SECONDS 30

static struct { char token[SESSIONS][TOKEN]; uint8_t next; } sessions;  // used only by the server's task
static int failures;
static int64_t locked_until;

static void save_sessions(void) {
    nvs_handle_t h;
    if (nvs_open("cubo", NVS_READWRITE, &h) != ESP_OK) return;
    if (nvs_set_blob(h, "sessions", &sessions, sizeof sessions) == ESP_OK) nvs_commit(h);
    nvs_close(h);
}

static void load_sessions(void) {
    nvs_handle_t h;
    size_t n = sizeof sessions;
    if (nvs_open("cubo", NVS_READONLY, &h) != ESP_OK) return;
    if (nvs_get_blob(h, "sessions", &sessions, &n) != ESP_OK || n != sizeof sessions || sessions.next >= SESSIONS) memset(&sessions, 0, sizeof sessions);
    nvs_close(h);
    for (int i = 0; i < SESSIONS; i++) sessions.token[i][TOKEN - 1] = 0;
}

// Takes the same time whatever the difference, so timing tells nothing.
static bool same(const char *a, const char *b) {
    size_t n = strlen(a), m = strlen(b);
    unsigned diff = n ^ m;
    for (size_t i = 0; i < n; i++) diff |= a[i] ^ (m ? b[i % m] : 1);
    return !diff;
}

static bool locked(void) { return esp_timer_get_time() < locked_until; }

static bool right_key(const char *given) {
    char key[64];
    if (locked()) return false;
    key_get(key);
    if (same(given, key)) {
        failures = 0;
        return true;
    }
    if (++failures >= MAX_FAILURES) failures = 0, locked_until = esp_timer_get_time() + LOCK_SECONDS * 1000000LL;
    return false;
}

static int session_of(httpd_req_t *r) {
    char token[TOKEN + 4];
    size_t n = sizeof token;
    if (httpd_req_get_cookie_val(r, "cubo", token, &n) != ESP_OK || strlen(token) != TOKEN - 1) return -1;
    for (int i = 0; i < SESSIONS; i++) if (sessions.token[i][0] && same(token, sessions.token[i])) return i;
    return -1;
}

// Programs may send the password with each request instead of keeping a session.
static bool basic_auth(httpd_req_t *r) {
    char h[128];
    unsigned char plain[96];
    size_t n;
    if (httpd_req_get_hdr_value_str(r, "Authorization", h, sizeof h) != ESP_OK || strncmp(h, "Basic ", 6)) return false;
    if (mbedtls_base64_decode(plain, sizeof plain - 1, &n, (unsigned char *)h + 6, strlen(h + 6))) return false;
    plain[n] = 0;
    return !strncmp((char *)plain, "cubo:", 5) && right_key((char *)plain + 5);
}

static bool from_setup(httpd_req_t *r) {
    struct sockaddr_in6 a;
    socklen_t n = sizeof a;
    if (getsockname(httpd_req_to_sockfd(r), (struct sockaddr *)&a, &n)) return false;
    uint32_t ip = a.sin6_family == AF_INET6 ? a.sin6_addr.un.u32_addr[3] : ((struct sockaddr_in *)&a)->sin_addr.s_addr;
    return ip == PP_HTONL(LWIP_MAKEU32(192, 168, 4, 1));
}

static esp_err_t fail(httpd_req_t *r, const char *why) { return httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, why); }

// Browsers cannot send X-Cubo from another site, so other pages cannot trigger changes.
static bool foreign_post(httpd_req_t *r) {
    char x[4];
    if (r->method != HTTP_POST || httpd_req_get_hdr_value_str(r, "X-Cubo", x, sizeof x) == ESP_OK) return false;
    httpd_resp_send_err(r, HTTPD_403_FORBIDDEN, "X-Cubo header missing");
    return true;
}

static bool denied(httpd_req_t *r) {
    if (session_of(r) >= 0 || basic_auth(r)) return foreign_post(r);
    httpd_resp_set_status(r, "401 Unauthorized");
    httpd_resp_sendstr(r, "entre com a senha");
    return true;
}

static bool denied_unless_setup(httpd_req_t *r) { return from_setup(r) ? foreign_post(r) : denied(r); }

static bool body(httpd_req_t *r, char *b, size_t size) {
    if (r->content_len >= size) return false;
    for (size_t got = 0; got < r->content_len;) {
        int n = httpd_req_recv(r, b + got, r->content_len - got);
        if (n <= 0) return false;
        got += n;
    }
    b[r->content_len] = 0;
    return true;
}

// Quotes a string for JSON. Network names may hold any byte.
static const char *quoted(const char *s, char *out, size_t size) {
    size_t n = 0;
    out[n++] = '"';
    for (; *s && n + 8 < size; s++) {
        if ((uint8_t)*s < 32 || *s == '"' || *s == '\\') n += snprintf(out + n, size - n, "\\u%04x", (uint8_t)*s);
        else out[n++] = *s;
    }
    strcpy(out + n, "\"");
    return out;
}

static esp_err_t home(httpd_req_t *r) {
    if (from_setup(r)) return httpd_resp_sendstr(r, setup_html);
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_sendstr(r, session_of(r) >= 0 || basic_auth(r) ? panel_html : login_html);
}

// Body: the password. Answers with a cookie that keeps this browser signed in.
static esp_err_t login(httpd_req_t *r) {
    char b[64], cookie[128];
    if (foreign_post(r)) return ESP_OK;
    bool ok = body(r, b, sizeof b) && right_key(b);
    if (!ok) {
        httpd_resp_set_status(r, locked() ? "429 Too Many Requests" : "401 Unauthorized");
        return httpd_resp_sendstr(r, "senha incorreta");
    }
    char *token = sessions.token[sessions.next];
    for (int i = 0; i < 4; i++) sprintf(token + i * 8, "%08lx", (unsigned long)esp_random());
    sessions.next = (sessions.next + 1) % SESSIONS;
    save_sessions();
    snprintf(cookie, sizeof cookie, "cubo=%s; Path=/; Max-Age=31536000; HttpOnly; SameSite=Strict", token);
    httpd_resp_set_hdr(r, "Set-Cookie", cookie);
    return httpd_resp_sendstr(r, "ok");
}

static esp_err_t logout(httpd_req_t *r) {
    int i = session_of(r);
    if (foreign_post(r)) return ESP_OK;
    if (i >= 0) memset(sessions.token[i], 0, TOKEN), save_sessions();
    httpd_resp_set_hdr(r, "Set-Cookie", "cubo=; Path=/; Max-Age=0; HttpOnly; SameSite=Strict");
    return httpd_resp_sendstr(r, "ok");
}

// Phones test the network by asking for pages of their own; sending them here opens the setup page.
static esp_err_t lost(httpd_req_t *r, httpd_err_code_t e) {
    if (!from_setup(r)) return httpd_resp_send_err(r, HTTPD_404_NOT_FOUND, "nao existe");
    httpd_resp_set_status(r, "302 Found");
    httpd_resp_set_hdr(r, "Location", "http://192.168.4.1/");
    return httpd_resp_sendstr(r, "");
}

static esp_err_t state(httpd_req_t *r) {
    char b[1300], name[200], hash[10], clock[8] = "";
    if (denied(r)) return ESP_OK;
    net_status_t n;
    phone_status_t p;
    net_status(&n);
    phone_status(&p);
    const phone_trace_t k = phone_trace;
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    if (now > 1700000000) strftime(clock, sizeof clock, "%H:%M", &tm);
    const settings_t s = settings;
    // Bytes of stack each task never used.
    static const char *const tasks[] = {"display", "touch", "net", "dns", "phone", "player", "httpd", "nimble_host", "sys_evt", "tiT", "wifi"};
    char stacks[200];
    for (int i = 0, at = 0; i < sizeof tasks / sizeof *tasks; i++) {
        TaskHandle_t t = xTaskGetHandle(tasks[i]);
        at += snprintf(stacks + at, sizeof stacks - at, "%s=%d ", tasks[i], t ? (int)uxTaskGetStackHighWaterMark(t) : -1);
    }
    esp_app_get_elf_sha256(hash, sizeof hash);  // short fingerprint of this build
    const esp_partition_t *app = esp_ota_get_running_partition();
    snprintf(b, sizeof b,
             "{\"rede\":%s,\"ip\":\"%s\",\"sinal\":%d,\"hora\":\"%s\",\"ligado\":%lld,\"memoria\":%lu,\"minima\":%lu,\"quadros\":%d,\"tela\":\"%s\","
             "\"pilhas\":\"%s\",\"versao\":\"%s\",\"particao\":\"%s\",\"confirmado\":%d,\"brilho\":%d,\"noite\":%d,\"noite_brilho\":%d,\"de\":%d,\"ate\":%d,\"fuso\":%d,\"textos\":%d,\"tempo\":%d,\"novos\":%d,\"letras\":%d,\"letra\":%d,\"musica\":\"%s\",\"bloco\":%u,\"iphone\":\"%s\",\"rastro\":\"ev=%d novos=%d antigos=%d removidos=%d pedidos=%d bytes=%d entregues=%d tempo=%d mtu=%d erro=%d buscas=%d inicio=%d etapa=%d elo=%d insiste=%d resp=%d cifra=%d quedas=%d\",\"fusos\":[",
             quoted(n.ssid, name, sizeof name), n.ip, n.signal, clock, esp_timer_get_time() / 1000000, (unsigned long)esp_get_free_heap_size(),
             (unsigned long)esp_get_minimum_free_heap_size(), display_fps(), esp_err_to_name(display_error()), stacks, hash, app->label, guard_confirmed(), s.bright, s.night_on, s.night_bright, s.night_from, s.night_to, s.zone, s.texts, s.stay, s.new_apps, s.words, words_ready(),
             (const char *[]){"nenhum", "procurando", "ligado"}[player_link()], (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT), p.ready ? "ligado" : p.connected ? "aguardando permissao" : p.known ? "fora do alcance" : "nenhum",
             k.events, k.fresh, k.old, k.removed, k.asked, k.bytes, k.delivered, k.timeouts, k.mtu, k.error, k.tries, k.start, k.step, k.link, k.asks, k.answer, k.locked, phone_drops());
    httpd_resp_set_type(r, "application/json");
    httpd_resp_sendstr_chunk(r, b);
    const char *const *zones;
    int count = settings_zones(&zones);
    for (int i = 0; i < count; i++) {
        snprintf(b, sizeof b, "%s\"%s\"", i ? "," : "", zones[i]);
        httpd_resp_sendstr_chunk(r, b);
    }
    httpd_resp_sendstr_chunk(r, "]}");
    return httpd_resp_sendstr_chunk(r, NULL);
}

static void take(const char *q, const char *key, uint8_t *v) {
    char t[8], *end;
    if (httpd_query_key_value(q, key, t, sizeof t) != ESP_OK) return;
    long n = strtol(t, &end, 10);
    *v = end != t && !*end && n >= 0 && n < 255 ? n : 255;  // 255 is invalid everywhere
}

static esp_err_t set(httpd_req_t *r) {
    char q[128];
    if (denied(r)) return ESP_OK;
    if (!body(r, q, sizeof q)) return fail(r, "dados invalidos");
    settings_t s = settings;
    take(q, "brilho", &s.bright), take(q, "noite", &s.night_on), take(q, "noite_brilho", &s.night_bright);
    take(q, "de", &s.night_from), take(q, "ate", &s.night_to), take(q, "fuso", &s.zone), take(q, "textos", &s.texts), take(q, "tempo", &s.stay), take(q, "novos", &s.new_apps), take(q, "letras", &s.words);
    return settings_save(&s) == ESP_OK ? httpd_resp_sendstr(r, "Salvo") : fail(r, "valor fora do limite");
}

static esp_err_t scan(httpd_req_t *r) {
    char b[260], name[200];
    if (denied_unless_setup(r)) return ESP_OK;
    wifi_scan_config_t c = {.scan_time.active = {.min = 60, .max = 120}};
    uint16_t n = 0;
    wifi_ap_record_t *found = NULL;
    if (esp_wifi_scan_start(&c, true) == ESP_OK) esp_wifi_scan_get_ap_num(&n);
    if (n > 24) n = 24;
    if (n) found = malloc(n * sizeof *found);
    if (!found || esp_wifi_scan_get_ap_records(&n, found) != ESP_OK) n = 0;
    esp_wifi_clear_ap_list();
    httpd_resp_set_type(r, "application/json");
    httpd_resp_sendstr_chunk(r, "[");
    for (int i = 0, sent = 0; i < n; i++) {
        bool again = !found[i].ssid[0];  // hidden, or already listed with a better signal
        for (int j = 0; j < i; j++) again |= !strcmp((char *)found[j].ssid, (char *)found[i].ssid);
        if (again) continue;
        snprintf(b, sizeof b, "%s{\"nome\":%s,\"sinal\":%d,\"aberta\":%d}", sent++ ? "," : "", quoted((char *)found[i].ssid, name, sizeof name), found[i].rssi, found[i].authmode == WIFI_AUTH_OPEN);
        httpd_resp_sendstr_chunk(r, b);
    }
    free(found);
    httpd_resp_sendstr_chunk(r, "]");
    return httpd_resp_sendstr_chunk(r, NULL);
}

// Body: network name, newline, password.
static esp_err_t wifi(httpd_req_t *r) {
    char b[112];
    if (denied_unless_setup(r)) return ESP_OK;
    char *pass = body(r, b, sizeof b) ? strchr(b, '\n') : NULL;
    if (!pass) return fail(r, "dados invalidos");
    *pass++ = 0;
    if (networks_add(b, pass, net_slot()) != ESP_OK) return fail(r, "rede ou senha invalida");
    net_retry();
    return httpd_resp_sendstr(r, "Salvo");
}

static esp_err_t progress(httpd_req_t *r) {
    char b[80];
    if (denied_unless_setup(r)) return ESP_OK;
    net_status_t n;
    net_status(&n);
    snprintf(b, sizeof b, "{\"ligado\":%d,\"tentando\":%d,\"falhou\":%d,\"ip\":\"%s\"}", n.online, n.trying, n.failed, n.ip);
    httpd_resp_set_type(r, "application/json");
    return httpd_resp_sendstr(r, b);
}

static esp_err_t key(httpd_req_t *r) {
    char b[64];
    if (denied(r)) return ESP_OK;
    if (!body(r, b, sizeof b) || key_set(b) != ESP_OK) return fail(r, "use de 8 a 40 letras, numeros ou sinais, sem espaco nem acento");
    memset(&sessions, 0, sizeof sessions);  // every browser signs in again
    save_sessions();
    return httpd_resp_sendstr(r, "Senha trocada");
}

static esp_err_t restart(httpd_req_t *r, const char *msg) {
    httpd_resp_sendstr(r, msg);
    vTaskDelay(pdMS_TO_TICKS(500));
    esp_restart();
}

static esp_err_t reboot(httpd_req_t *r) { return denied(r) ? ESP_OK : restart(r, "Reiniciando"); }

static esp_err_t next(httpd_req_t *r) {
    if (denied(r)) return ESP_OK;
    display_touch(2);
    return httpd_resp_sendstr(r, "ok");
}

static esp_err_t update(httpd_req_t *r) {
    static char buf[4096];
    if (denied(r)) return ESP_OK;
    // Until confirmed, the other slot is the only way back.
    if (!guard_confirmed()) return fail(r, "firmware ainda nao confirmado");
    const esp_partition_t *p = esp_ota_get_next_update_partition(NULL);
    if (!p || !r->content_len || r->content_len > p->size) return fail(r, "tamanho invalido");
    display_hold(200);
    esp_ota_handle_t h;
    esp_err_t e = esp_ota_begin(p, OTA_WITH_SEQUENTIAL_WRITES, &h);
    if (e == ESP_OK) {
        for (int left = r->content_len, stalls = 0; left > 0 && e == ESP_OK;) {
            int n = httpd_req_recv(r, buf, left < sizeof buf ? left : sizeof buf);
            if (n == HTTPD_SOCK_ERR_TIMEOUT && ++stalls < 5) continue;
            if (n <= 0) {
                e = ESP_FAIL;
                break;
            }
            stalls = 0;
            left -= n;
            e = esp_ota_write(h, buf, n);
        }
        if (e != ESP_OK) esp_ota_abort(h);
        else e = esp_ota_end(h);  // checks image hash and chip type
        if (e == ESP_OK) e = esp_ota_set_boot_partition(p);
    }
    if (e == ESP_OK) return restart(r, "Gravado, reiniciando");
    display_hold(0);
    return fail(r, "envio falhou; versao atual mantida");
}

// Body: application, title and message, one per line. Lets a computer send notifications too.
static esp_err_t notify(httpd_req_t *r) {
    static uint32_t uid = 0xFFFF0000;
    char b[400];
    if (denied(r)) return ESP_OK;
    char *title = body(r, b, sizeof b) ? strchr(b, '\n') : NULL, *text = title ? strchr(title + 1, '\n') : NULL;
    if (!text) return fail(r, "envie aplicativo, titulo e texto, um por linha");
    notice_t n = {.uid = uid++};
    notices_clean(n.app, sizeof n.app, (uint8_t *)b, title - b);
    notices_clean(n.title, sizeof n.title, (uint8_t *)title + 1, text - title - 1);
    notices_clean(n.text, sizeof n.text, (uint8_t *)text + 1, strlen(text + 1));
    notices_add(&n);
    return httpd_resp_sendstr(r, "ok");
}

static esp_err_t apps(httpd_req_t *r) {
    char b[420], id[200], name[120];
    app_t a;
    if (denied(r)) return ESP_OK;
    httpd_resp_set_type(r, "application/json");
    httpd_resp_sendstr_chunk(r, "[");
    for (int i = 0; apps_get(i, &a); i++) {
        snprintf(b, sizeof b, "%s{\"id\":%s,\"nome\":%s,\"ativo\":%d}", i ? "," : "", quoted(a.id, id, sizeof id), quoted(a.name, name, sizeof name), a.on);
        httpd_resp_sendstr_chunk(r, b);
    }
    httpd_resp_sendstr_chunk(r, "]");
    return httpd_resp_sendstr_chunk(r, NULL);
}

// Body: identifier of the application, newline, 1 to show or 0 to hide.
static esp_err_t app(httpd_req_t *r) {
    char b[64];
    if (denied(r)) return ESP_OK;
    char *on = body(r, b, sizeof b) ? strchr(b, '\n') : NULL;
    if (!on || (on[1] != '0' && on[1] != '1') || on[2]) return fail(r, "dados invalidos");
    *on = 0;
    return apps_allow(b, on[1] == '1') ? httpd_resp_sendstr(r, "Salvo") : fail(r, "aplicativo desconhecido");
}

// The Music app comes here with the code typed by the person. Open to all, but only while pairing, for five guesses.
static esp_err_t pair(httpd_req_t *r) {
    char q[160] = "", proof[40] = "";
    // cmpa holding our identity, our name and our kind
    uint8_t b[] = "cmpa\0\0\0\x28" "cmpg\0\0\0\x08" "........" "cmnm\0\0\0\x04" "Cubo" "cmty\0\0\0\x04" "iPod";
    httpd_req_get_url_query_str(r, q, sizeof q);
    if (httpd_query_key_value(q, "pairingcode", proof, sizeof proof) != ESP_OK || !player_paired(proof, b + 16)) return httpd_resp_send_err(r, HTTPD_404_NOT_FOUND, "codigo errado");
    httpd_resp_set_type(r, "application/x-dmap-tagged");
    return httpd_resp_send(r, (char *)b, sizeof b - 1);
}

static esp_err_t player(httpd_req_t *r) {
    char b[12];
    if (denied(r)) return ESP_OK;
    if (!body(r, b, sizeof b)) return fail(r, "dados invalidos");
    if (!strcmp(b, "ligar")) player_pair(true);
    else if (!strcmp(b, "esquecer")) player_forget();
    else return fail(r, "pedido desconhecido");
    return httpd_resp_sendstr(r, "ok");
}

static esp_err_t phone(httpd_req_t *r) {
    char b[12];
    if (denied(r)) return ESP_OK;
    if (!body(r, b, sizeof b)) return fail(r, "dados invalidos");
    if (!strcmp(b, "esquecer")) phone_forget();
    else return fail(r, "pedido desconhecido");
    return httpd_resp_sendstr(r, "iPhone esquecido");
}

esp_err_t web_start(void) {
    static const httpd_uri_t pages[] = {
        {"/", HTTP_GET, home, NULL}, {"/api/login", HTTP_POST, login, NULL}, {"/api/logout", HTTP_POST, logout, NULL}, {"/api/state", HTTP_GET, state, NULL}, {"/api/scan", HTTP_GET, scan, NULL}, {"/api/progress", HTTP_GET, progress, NULL},
        {"/api/set", HTTP_POST, set, NULL}, {"/api/wifi", HTTP_POST, wifi, NULL}, {"/api/key", HTTP_POST, key, NULL}, {"/next", HTTP_POST, next, NULL},
        {"/notify", HTTP_POST, notify, NULL}, {"/api/phone", HTTP_POST, phone, NULL}, {"/api/apps", HTTP_GET, apps, NULL}, {"/api/app", HTTP_POST, app, NULL}, {"/api/player", HTTP_POST, player, NULL}, {"/pair", HTTP_GET, pair, NULL}, {"/update", HTTP_POST, update, NULL}, {"/reboot", HTTP_POST, reboot, NULL}};
    httpd_handle_t s;
    httpd_config_t c = HTTPD_DEFAULT_CONFIG();
    c.stack_size = 7168;
    c.max_uri_handlers = sizeof pages / sizeof *pages;
    c.lru_purge_enable = true;
    c.max_open_sockets = 5;
    load_sessions();
    esp_err_t e = httpd_start(&s, &c);
    for (int i = 0; e == ESP_OK && i < c.max_uri_handlers; i++) e = httpd_register_uri_handler(s, &pages[i]);
    if (e == ESP_OK) e = httpd_register_err_handler(s, HTTPD_404_NOT_FOUND, lost);
    return e;
}
