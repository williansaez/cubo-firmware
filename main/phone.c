#include "phone.h"
#include <string.h>
#include "apps.h"
#include "esp_check.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "notices.h"
#include "services/gap/ble_svc_gap.h"
#include "settings.h"

#define QUEUE 24
#define NONE BLE_HS_CONN_HANDLE_NONE
#define SETTLE 4000000  // after connecting, the iPhone repeats what it already had, not always marked as old

static const char *TAG = "phone";
// Apple Notification Center Service and its characteristics, last byte first.
static const ble_uuid128_t service = BLE_UUID128_INIT(0xD0, 0x00, 0x2D, 0x12, 0x1E, 0x4B, 0x0F, 0xA4, 0x99, 0x4E, 0xCE, 0xB5, 0x31, 0xF4, 0x05, 0x79);
static const ble_uuid128_t source_id = BLE_UUID128_INIT(0xBD, 0x1D, 0xA2, 0x99, 0xE6, 0x25, 0x58, 0x8C, 0xD9, 0x42, 0x01, 0x63, 0x0D, 0x12, 0xBF, 0x9F);
static const ble_uuid128_t control_id = BLE_UUID128_INIT(0xD9, 0xD9, 0xAA, 0xFD, 0xBD, 0x9B, 0x21, 0x98, 0xA8, 0x49, 0xE1, 0x45, 0xF3, 0xD8, 0xD1, 0x69);
static const ble_uuid128_t data_id = BLE_UUID128_INIT(0xFB, 0x7B, 0x7C, 0xCE, 0x6A, 0xB3, 0x44, 0xBE, 0xB5, 0x4B, 0xD6, 0x24, 0xE9, 0xC6, 0xEA, 0x22);

volatile phone_trace_t phone_trace;
static volatile uint16_t conn = NONE;
static volatile bool secure, ready, known;
static volatile int passkey = -1;
static volatile int64_t pair_until, next_try, ready_at, joined_at;
static uint8_t own_address;
static uint16_t first, last, source, control, data, source_switch, data_switch;

/* Requests waiting for the iPhone; filled by the Bluetooth task and served by ours. */
static struct { uint32_t uid; uint8_t category; bool old; } queue[QUEUE];
static volatile int waiting;
static portMUX_TYPE guard = portMUX_INITIALIZER_UNLOCKED;

/* The answer being put together. */
enum { IDLE, ATTRIBUTES, NAME };
static volatile int asking;
static volatile int64_t deadline;
static uint8_t answer[480];
static volatile int answered;
static notice_t current;
static char app_id[64];
static bool only_app;  // an old notification: only its application matters, to fill the list of the panel

static int on_gap(struct ble_gap_event *e, void *a);
static volatile int drops;

static bool pairing(void) { return !known || esp_timer_get_time() < pair_until; }

static void refresh_known(void) {
    int n = 0;
    ble_store_util_count(BLE_STORE_OBJ_TYPE_PEER_SEC, &n);
    known = n > 0;
}

static void advertise(void) {
    struct ble_hs_adv_fields f = {.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP, .sol_uuids128 = &service, .sol_num_uuids128 = 1,
                                  .name = (const uint8_t *)"Cubo", .name_len = 4, .name_is_complete = 1};
    struct ble_gap_adv_params p = {.conn_mode = BLE_GAP_CONN_MODE_UND, .disc_mode = BLE_GAP_DISC_MODE_GEN, .itvl_min = 320, .itvl_max = 400};  // 200-250 ms
    if (ble_gap_adv_set_fields(&f) == 0) ble_gap_adv_start(own_address, NULL, BLE_HS_FOREVER, &p, on_gap, NULL);
}

/* ---- finding the service and asking for its notifications ---- */

static int on_ready(uint16_t c, const struct ble_gatt_error *e, struct ble_gatt_attr *a, void *x) {
    phone_trace.error = e->status;
    ready_at = esp_timer_get_time();
    ready = e->status == 0;  // refused until the person allows notifications; tried again later
    return 0;
}

static int subscribe(uint16_t handle, ble_gatt_attr_fn *then) {
    static const uint8_t on[2] = {1, 0};
    return ble_gattc_write_flat(conn, handle, on, sizeof on, then, NULL);
}

static int on_data_ready(uint16_t c, const struct ble_gatt_error *e, struct ble_gatt_attr *a, void *x) {
    phone_trace.error = e->status;
    if (e->status == 0) subscribe(source_switch, on_ready);
    return 0;
}

// Finds the switch (client configuration) of each characteristic that sends notifications.
static int on_descriptor(uint16_t c, const struct ble_gatt_error *e, uint16_t value, const struct ble_gatt_dsc *d, void *x) {
    phone_trace.step = 300 + e->status;
    if (e->status == 0) {
        // Switches come after their value; the closest value before one is its owner.
        if (ble_uuid_u16(&d->uuid.u) == BLE_GATT_DSC_CLT_CFG_UUID16) {
            uint16_t owner = 0;
            if (source < d->handle) owner = source;
            if (data < d->handle && data > owner) owner = data;
            if (control < d->handle && control > owner) owner = control;
            if (owner == source) source_switch = d->handle;
            if (owner == data) data_switch = d->handle;
        }
    } else if (e->status == BLE_HS_EDONE && source_switch && data_switch) {
        subscribe(data_switch, on_data_ready);
    } else {
        phone_trace.error = 1000 + e->status;
    }
    return 0;
}

static int on_characteristic(uint16_t c, const struct ble_gatt_error *e, const struct ble_gatt_chr *chr, void *x) {
    phone_trace.step = 200 + e->status;
    if (e->status == 0) {
        if (!ble_uuid_cmp(&chr->uuid.u, &source_id.u)) source = chr->val_handle;
        if (!ble_uuid_cmp(&chr->uuid.u, &control_id.u)) control = chr->val_handle;
        if (!ble_uuid_cmp(&chr->uuid.u, &data_id.u)) data = chr->val_handle;
    } else if (e->status == BLE_HS_EDONE && source && control && data) {
        ble_gattc_disc_all_dscs(c, first, last, on_descriptor, NULL);
    }
    return 0;
}

static int on_service(uint16_t c, const struct ble_gatt_error *e, const struct ble_gatt_svc *s, void *x) {
    phone_trace.step = 100 + e->status;
    if (e->status == 0) first = s->start_handle, last = s->end_handle;
    else if (e->status == BLE_HS_EDONE && first) ble_gattc_disc_all_chrs(c, first, last, on_characteristic, NULL);
    return 0;
}

/* ---- notifications ---- */

static void on_source(const uint8_t *p, int n) {
    if (n < 8) return;
    uint32_t uid = p[4] | p[5] << 8 | p[6] << 16 | (uint32_t)p[7] << 24;
    phone_trace.events++;
    if (p[0] == 2) phone_trace.removed++;
    if (p[0] == 0 && p[1] & 4) phone_trace.old++;
    if (p[0] == 2) {
        notices_remove(uid);
    } else if (p[0] == 0) {
        bool old = p[1] & 4 || !ready || esp_timer_get_time() - ready_at < SETTLE;
        if (!old) phone_trace.fresh++;
        portENTER_CRITICAL(&guard);
        if (waiting < (old ? QUEUE - 8 : QUEUE)) queue[waiting].uid = uid, queue[waiting].category = p[2], queue[waiting].old = old, waiting++;
        portEXIT_CRITICAL(&guard);
    }
}

static void forget_connection(void) {
    conn = NONE;
    secure = ready = false;
    passkey = -1;
    source = control = data = first = last = source_switch = data_switch = 0;
    asking = IDLE;
    waiting = 0;
}

static int on_gap(struct ble_gap_event *e, void *a) {
    struct ble_gap_conn_desc d;
    switch (e->type) {
    case BLE_GAP_EVENT_CONNECT:
        forget_connection();
        if (e->connect.status) advertise();
        else {
            phone_trace = (phone_trace_t){0};
            joined_at = esp_timer_get_time();
            conn = e->connect.conn_handle;
        }
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        drops++;
        forget_connection();
        advertise();
        break;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        advertise();
        break;
    case BLE_GAP_EVENT_PASSKEY_ACTION:
        if (e->passkey.params.action != BLE_SM_IOACT_DISP || !pairing()) {
            ble_gap_terminate(e->passkey.conn_handle, BLE_ERR_REM_USER_CONN_TERM);  // a stranger, outside pairing time
        } else {
            struct ble_sm_io io = {.action = BLE_SM_IOACT_DISP, .passkey = esp_random() % 1000000};
            if (ble_sm_inject_io(e->passkey.conn_handle, &io) == 0) passkey = io.passkey;
        }
        break;
    case BLE_GAP_EVENT_ENC_CHANGE:
        phone_trace.locked = 100 + e->enc_change.status;
        passkey = -1;
        if (e->enc_change.status == 0 && ble_gap_conn_find(e->enc_change.conn_handle, &d) == 0 && d.sec_state.authenticated) {
            secure = true;
            pair_until = 0;
            next_try = 0;
            refresh_known();
            ble_gattc_exchange_mtu(conn, NULL, NULL);
        } else {
            ble_gap_terminate(e->enc_change.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        }
        break;
    case BLE_GAP_EVENT_REPEAT_PAIRING:  // the iPhone forgot the cube and is back
        if (!pairing() || ble_gap_conn_find(e->repeat_pairing.conn_handle, &d)) return BLE_GAP_REPEAT_PAIRING_IGNORE;
        ble_store_util_delete_peer(&d.peer_id_addr);
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    case BLE_GAP_EVENT_NOTIFY_RX: {
        uint8_t b[260];
        uint16_t n = 0;
        if (ble_hs_mbuf_to_flat(e->notify_rx.om, b, sizeof b, &n)) break;
        if (e->notify_rx.attr_handle == source) on_source(b, n);
        if (e->notify_rx.attr_handle == data && asking && answered + n <= sizeof answer) {
            memcpy(answer + answered, b, n);
            phone_trace.bytes += n;
            answered += n;  // read by our task only after it grows
        }
        break;
    }
    case BLE_GAP_EVENT_MTU:
        phone_trace.mtu = e->mtu.value;
        break;
    default:
        break;
    }
    return 0;
}

/* ---- our task: asks for the texts, one notification at a time ---- */

static bool ask(int what, const void *request, int n) {
    answered = 0;
    asking = what;
    deadline = esp_timer_get_time() + 4000000;
    phone_trace.asked++;
    if (ble_gattc_write_flat(conn, control, request, n, NULL, NULL) == 0) return true;
    asking = IDLE;
    return false;
}

static void ask_attributes(void) {
    portENTER_CRITICAL(&guard);
    uint32_t uid = queue[0].uid;
    uint8_t category = queue[0].category;
    only_app = queue[0].old;
    waiting--;
    memmove(&queue[0], &queue[1], waiting * sizeof *queue);
    portEXIT_CRITICAL(&guard);
    current = (notice_t){.uid = uid, .category = category};
    // Command 0; then application, title (up to 60 bytes) and message (up to 236).
    uint8_t q[] = {0, uid, uid >> 8, uid >> 16, uid >> 24, 0, 1, 60, 0, 3, 236, 0};
    ask(ATTRIBUTES, q, only_app ? 6 : sizeof q);
}

static void deliver(const char *name) {
    app_t a;
    bool allowed = apps_find(app_id, &a) ? a.on : settings.new_apps;
    asking = IDLE;
    if (only_app || !allowed) return;
    strlcpy(current.app, name, sizeof current.app);
    phone_trace.delivered++;
    notices_add(&current);
}

static void read_attributes(void) {
    int n = answered, at = 5;
    const uint8_t *part[3] = {0};
    int size[3] = {0};
    if (n < 5 || answer[0] != 0) return;
    for (int i = 0; i < (only_app ? 1 : 3); i++) {
        if (at + 3 > n) return;  // more to come
        size[i] = answer[at + 1] | answer[at + 2] << 8;
        part[i] = answer + at + 3;
        at += 3 + size[i];
        if (at > n) return;
    }
    int id = size[0] < (int)sizeof app_id - 1 ? size[0] : (int)sizeof app_id - 1;
    memcpy(app_id, part[0], id);
    app_id[id] = 0;
    notices_clean(current.title, sizeof current.title, part[1], size[1]);
    notices_clean(current.text, sizeof current.text, part[2], size[2]);
    app_t a;
    if (apps_find(app_id, &a)) return deliver(a.name);
    uint8_t q[sizeof app_id + 2] = {1};  // command 1: the name of the application
    memcpy(q + 1, app_id, id + 1);
    q[id + 2] = 0;
    if (!ask(NAME, q, id + 3)) deliver("iPhone");
}

static void read_name(void) {
    int n = answered, id = strlen(app_id), at = id + 2;  // command, identifier and its final zero
    if (n < at + 3) return;
    int size = answer[at + 1] | answer[at + 2] << 8;
    if (n < at + 3 + size) return;
    char name[28];
    notices_clean(name, sizeof name, answer + at + 3, size);
    if (!name[0]) strcpy(name, "iPhone");
    apps_add(app_id, name);
    deliver(name);
}

// A returning iPhone encrypts by itself, sometimes before we are told of the connection. Asking for encryption then
// leaves a request that never ends and drops the link after 30 s. So this looks at the link first, asks only when it
// is still open, and as a last resort drops the connection so that the iPhone starts over.
static void push_security(int64_t now) {
    static int64_t next_ask;
    struct ble_gap_conn_desc d;
    if (passkey >= 0 || now < next_ask) return;
    next_ask = now + 1000000;
    if (ble_gap_conn_find(conn, &d)) return;
    phone_trace.link = d.sec_state.encrypted | d.sec_state.authenticated << 1 | d.sec_state.bonded << 2;
    if (d.sec_state.encrypted && d.sec_state.authenticated) {
        secure = true;
        next_try = 0;
    } else if (now - joined_at > 60000000 || (known && !pairing() && now - joined_at > 12000000)) {
        ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
    } else if (now - joined_at > 2000000) {
        phone_trace.asks++;
        phone_trace.answer = ble_gap_security_initiate(conn);
        next_ask = now + 3000000;
    }
}

static void phone_task(void *a) {
    for (;; vTaskDelay(pdMS_TO_TICKS(40))) {
        int64_t now = esp_timer_get_time();
        if (conn == NONE) continue;
        if (!secure) {
            push_security(now);
            continue;
        }
        if (!ready) {
            if (now < next_try) continue;
            next_try = now + 4000000;
            source = control = data = first = last = source_switch = data_switch = 0;
            phone_trace.tries++;
            phone_trace.start = ble_gattc_disc_svc_by_uuid(conn, &service.u, on_service, NULL);
        } else if (asking == ATTRIBUTES) {
            read_attributes();
        } else if (asking == NAME) {
            read_name();
        } else if (waiting) {
            ask_attributes();
        }
        if (asking && now > deadline) {
            phone_trace.timeouts++;
            if (asking == NAME) deliver("iPhone");
            asking = IDLE;  // no answer: goes on with the next one
        }
    }
}

static void on_sync(void) {
    refresh_known();
    if (ble_hs_util_ensure_addr(0) == 0 && ble_hs_id_infer_auto(0, &own_address) == 0) advertise();
}

static void host_task(void *a) {
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void ble_store_config_init(void);  // has no header

esp_err_t phone_start(void) {
    ESP_RETURN_ON_ERROR(nimble_port_init(), TAG, "bluetooth");
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_DISPLAY_ONLY;  // the number on the glass proves it is this cube
    ble_hs_cfg.sm_bonding = ble_hs_cfg.sm_mitm = ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_svc_gap_init();
    ble_svc_gap_device_name_set("Cubo");
    ble_store_config_init();
    nimble_port_freertos_init(host_task);
    return xTaskCreate(phone_task, "phone", 3584, NULL, 3, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

int phone_drops(void) { return drops; }

void phone_status(phone_status_t *s) { *s = (phone_status_t){known, pairing(), conn != NONE, ready, passkey}; }

void phone_pair(bool on) { pair_until = on ? esp_timer_get_time() + 120000000 : 0; }

void phone_forget(void) {
    if (conn != NONE) ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
    ble_store_clear();
    known = false;
}
