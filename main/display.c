// ST7789 240x240. Pins and register values come from the original firmware of this board.
#include "display.h"
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "net.h"
#include "notices.h"
#include "phone.h"
#include "player.h"
#include "reef.h"
#include "screens.h"
#include "secret.h"
#include "settings.h"
#include "taps.h"
#include "words.h"

#define SCLK 18
#define MOSI 23
#define CS 15
#define DC 2
#define RST 4
#define BL 25
#define SIZE 240
#define STRIP 8  // rows per transfer

static const char *TAG = "display";
static spi_device_handle_t spi;
static uint8_t mad;
static SemaphoreHandle_t lock;  // guards the bus and the DC pin
static volatile int64_t resume_at;
static volatile int fps;
static esp_err_t error = ESP_ERR_INVALID_STATE;
static volatile int touched;  // quick touches in a row, or TAPS_LONG; 0 once handled

static esp_err_t send(bool data, const void *p, size_t n) {
    spi_transaction_t t = {.length = n * 8, .tx_buffer = p};
    if (!n) return ESP_OK;
    gpio_set_level(DC, data);
    return spi_device_polling_transmit(spi, &t);
}

static esp_err_t reg(uint8_t cmd, const uint8_t *args, size_t n) {
    ESP_RETURN_ON_ERROR(send(false, &cmd, 1), TAG, "cmd");
    return send(true, args, n);
}

#define REG(cmd, ...) \
    ESP_RETURN_ON_ERROR(reg(cmd, (const uint8_t[]){__VA_ARGS__}, sizeof((const uint8_t[]){__VA_ARGS__})), TAG, "reg")

static esp_err_t config(uint8_t madctl, bool invert) {
    mad = madctl;
    REG(0x36, madctl);
    return reg(invert ? 0x21 : 0x20, NULL, 0);
}

// The prism mirrors the image, so the panel is mirrored horizontally (0x40). The panel is wired blue first (0x08).
#define DISPLAY_MADCTL 0x48

static esp_err_t init(void) {
    lock = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(lock, ESP_ERR_NO_MEM, TAG, "lock");
    ledc_timer_config_t lt = {.speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = LEDC_TIMER_8_BIT, .freq_hz = 5000, .clk_cfg = LEDC_AUTO_CLK};
    ledc_channel_config_t lc = {.gpio_num = BL, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_0, .duty = 256};
    ESP_RETURN_ON_ERROR(ledc_timer_config(&lt), TAG, "pwm timer");
    ESP_RETURN_ON_ERROR(ledc_channel_config(&lc), TAG, "pwm");
    gpio_config_t g = {.pin_bit_mask = 1ULL << DC | 1ULL << RST, .mode = GPIO_MODE_OUTPUT};
    ESP_RETURN_ON_ERROR(gpio_config(&g), TAG, "gpio");
    spi_bus_config_t b = {.mosi_io_num = MOSI, .miso_io_num = -1, .sclk_io_num = SCLK, .quadwp_io_num = -1, .quadhd_io_num = -1, .max_transfer_sz = SIZE * STRIP * 2};
    spi_device_interface_config_t d = {.mode = 3, .clock_speed_hz = 40 * 1000 * 1000, .spics_io_num = CS, .queue_size = 2};
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI3_HOST, &b, SPI_DMA_CH_AUTO), TAG, "bus");
    ESP_RETURN_ON_ERROR(spi_bus_add_device(SPI3_HOST, &d, &spi), TAG, "device");

    gpio_set_level(RST, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(RST, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(RST, 1);
    vTaskDelay(pdMS_TO_TICKS(150));
    ESP_RETURN_ON_ERROR(reg(0x11, NULL, 0), TAG, "wake");
    vTaskDelay(pdMS_TO_TICKS(120));
    REG(0xB6, 0x0A, 0x82);
    REG(0xB0, 0x00, 0xE0);
    REG(0x3A, 0x55);
    REG(0xB2, 0x0C, 0x0C, 0x00, 0x33, 0x33);
    REG(0xB7, 0x35);
    REG(0xBB, 0x28);
    REG(0xC0, 0x0C);
    REG(0xC2, 0x01, 0xFF);
    REG(0xC3, 0x10);
    REG(0xC4, 0x20);
    REG(0xC6, 0x0F);
    REG(0xD0, 0xA4, 0xA1);
    REG(0xE0, 0xD0, 0x00, 0x02, 0x07, 0x0A, 0x28, 0x32, 0x44, 0x42, 0x06, 0x0E, 0x12, 0x14, 0x17);
    REG(0xE1, 0xD0, 0x00, 0x02, 0x07, 0x0A, 0x28, 0x31, 0x54, 0x47, 0x0E, 0x1C, 0x17, 0x1B, 0x1E);
    ESP_RETURN_ON_ERROR(config(DISPLAY_MADCTL, false), TAG, "config");
    ESP_RETURN_ON_ERROR(reg(0x29, NULL, 0), TAG, "on");
    return ESP_OK;
}

// The glass shows 240 of the controller's 320 rows; mirrored rows start 80 further on.
static esp_err_t window(void) {
    int x = (mad & 0x80) && (mad & 0x20) ? 80 : 0, y = (mad & 0x80) && !(mad & 0x20) ? 80 : 0;
    int x2 = x + SIZE - 1, y2 = y + SIZE - 1;
    REG(0x2A, x >> 8, x, x2 >> 8, x2);
    REG(0x2B, y >> 8, y, y2 >> 8, y2);
    return reg(0x2C, NULL, 0);
}

static uint16_t *strips[2];  // one is filled while the other is on the wire
static spi_transaction_t tx[2];
static int slot, queued;

static void drain(void) {
    for (spi_transaction_t *t; queued; queued--) spi_device_get_trans_result(spi, &t, portMAX_DELAY);
}

// Queues the current strip and waits until the other one is free.
static esp_err_t push_strip(void) {
    spi_transaction_t *done;
    tx[slot] = (spi_transaction_t){.length = SIZE * STRIP * 16, .tx_buffer = strips[slot]};
    gpio_set_level(DC, 1);
    ESP_RETURN_ON_ERROR(spi_device_queue_trans(spi, &tx[slot], portMAX_DELAY), TAG, "queue");
    slot ^= 1;
    if (++queued < 2) return ESP_OK;
    queued--;
    return spi_device_get_trans_result(spi, &done, portMAX_DELAY);
}

static uint16_t swap(uint16_t c) { return c >> 8 | c << 8; }  // the panel wants the high byte first

typedef void (*painter_t)(int y0, int count, uint16_t *out);

static void show(painter_t paint) {
    if (window() != ESP_OK) return;
    for (int y = 0; y < SIZE; y += STRIP) {
        uint16_t *s = strips[slot];
        paint(y, STRIP, s);
        for (int i = 0; i < SIZE * STRIP; i++) s[i] = swap(s[i]);
        if (push_strip() != ESP_OK) break;
    }
    drain();
}

/* What the painters show; written only by the drawing task. */
static net_status_t net;
static phone_status_t phone;
static notice_t notice;
static int lift, backdrop;  // light left on the cover behind a notification, of 32
static char corner[24];
static const char *title, *detail;
static music_t music;
static char digits[12];

static void paint_black(int y0, int count, uint16_t *out) { memset(out, 0, SIZE * count * sizeof *out); }
static void paint_info(int y0, int count, uint16_t *out) { screen_info(net.ssid, net.ip, net.signal, y0, count, out); }
static void paint_join(int y0, int count, uint16_t *out) { screen_setup_join(AP_PASS, net.failed, y0, count, out); }
static void paint_passkey(int y0, int count, uint16_t *out) { screen_code("Digite no iPhone", digits, "", y0, count, out); }
static void paint_player_code(int y0, int count, uint16_t *out) { screen_code("No app Música", digits, "clique em Cubo e digite", y0, count, out); }
static void paint_music(int y0, int count, uint16_t *out) {
    bool cover = player_cover_lines(music.cover, y0, count, out);
    screen_music(music.title, music.artist, cover, music.playing, music.position, music.duration, y0, count, out);
}
static words_t words;
static int rise;
static void paint_words(int y0, int count, uint16_t *out) {
    if (!player_cover_lines(music.cover, y0, count, out)) paint_black(y0, count, out);
    screen_music("", "", true, true, music.position, music.duration, y0, count, out);
    screen_dim(7, count, out);
    screen_words(words.before, words.now, words.after, rise, y0, count, out);
}
static void paint_notice(int y0, int count, uint16_t *out) {
    bool over = music.on && player_cover_lines(music.cover, y0, count, out);
    if (over) {
        screen_music("", "", true, music.playing, music.position, music.duration, y0, count, out);  // one text at a time
        screen_dim(backdrop, count, out);
    }
    screen_notice(&notice, corner, lift, !settings.texts, over, y0, count, out);
}
static void paint_message(int y0, int count, uint16_t *out) { screen_message(title, detail, y0, count, out); }

static bool is_night(void) {
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    return now > 1700000000 && settings_is_night(t.tm_hour);
}

static void set_backlight(int percent) {
    static int shown = -1;
    int light = percent ? 1 + percent * percent * 254 / 10000 : 0;  // the eye sees squares
    int duty = 256 - light;  // the backlight is lit while the pin is low; 256 is always high, fully dark
    if (duty == shown) return;
    if (ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty) == ESP_OK && ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0) == ESP_OK) shown = duty;
}

#define CALL_SECONDS 45  // a call stays until the phone stops ringing, or this long

// Decides what to show and shows it. At rest there is an aquarium. Like on earphones: one touch feeds the fish or closes a page,
// two go forward and three go back through the notifications, with the network after the last one.
static void draw_frame(int64_t now) {
    static int view;
    static int64_t next_status, touched_at, hello_until, alert_at, gone_at, thanks_until;
    static unsigned seen;
    static bool setup_hidden, was_setup, was_online, alert, pair_open, was_ready, was_music, lyrics = true;
    static int shown_line = -2, last_rise;
    static unsigned music_serial;
    static int music_second;
    if (now >= next_status) {
        next_status = now + 250000;
        net_status(&net);
        phone_status(&phone);
        if (net.setup && !was_setup) setup_hidden = false;
        if (net.online && !was_online) hello_until = now + 4000000;
        if (phone.ready && !was_ready && pair_open) pair_open = false, thanks_until = now + 4000000;
        if (pair_open && !phone.pairing && !phone.connected) pair_open = false;
        was_setup = net.setup, was_online = net.online, was_ready = phone.ready;
    }
    // Views: 0 aquarium, then the notifications (or one page saying there are none), then the network.
    int count = notices_count(), last = (count ? count : 1) + 1;
    player_get(&music);
    int player_digits = player_code();
    bool setting_up = net.setup && !setup_hidden && now >= hello_until;

    if (notices_serial() != seen) {
        seen = notices_serial();
        if (notices_get(0, &notice)) alert = true, alert_at = now, gone_at = 0;
    }
    float age = (now - alert_at) / 1e6f, stay = notice.category == NOTICE_CALL ? CALL_SECONDS : settings.stay ? settings.stay : 1e9f;
    // Read or cleared on the phone, or the phone stopped ringing: the card leaves now.
    if (alert && !gone_at && !notices_has(notice.uid)) gone_at = now;
    float left = gone_at ? 0.3f - (now - gone_at) / 1e6f : stay - age;
    if (alert && left <= 0) alert = false;

    int taps = touched;
    if (taps) {
        touched = 0;
        touched_at = now;
        bool moving = taps == 2 || taps == 3;
        if (alert && moving) alert = false, view = 1;  // the card on screen is the newest: go on from it
        if (alert) {
            alert = false;
        } else if (player_digits >= 0) {
            player_pair(false);
        } else if (setting_up) {
            setup_hidden = true, setting_up = false;
        } else if (pair_open) {
            pair_open = false, phone_pair(false);
        } else if (view == 0 && music.on) {  // on the cover the touches control the music, and a long one opens the notifications
            // A long touch goes from the cover to the lyrics, and from there to the notifications.
            if (taps == TAPS_LONG && !lyrics && words_ready()) lyrics = true;
            else if (taps == TAPS_LONG) view = 1, lyrics = false;
            else if (taps <= 3) player_command(taps);
        } else if (taps == TAPS_LONG) {
            if (view == 0) pair_open = true, phone_pair(true);
            else if (view < last) notices_clear(), view = 0;
            else net_open_setup(), setup_hidden = false, view = 0;
        } else if (taps == 3) {
            view = view > 1 ? view - 1 : last;
        } else if (taps == 2) {
            view = view < last ? view + 1 : 1;
        } else if (taps == 1) {
            if (view) view = 0;
            else if (phone.known || phone.connected) reef_feed();
            else view = 1;  // the invitation is on the glass, not the aquarium
        }
    }
    if (view > last || (view && now - touched_at > 20000000)) view = 0;

    bool invite = !phone.known && !phone.connected && !view && !music.on, on_music = false;  // without an iPhone there is nothing to show but how to add one
    if (alert) {
        float in = age / 0.35f, out_ = left / 0.3f, k = in < 1 ? 1 - (1 - in) * (1 - in) : out_ < 1 ? out_ * out_ : 1;
        lift = (1 - k) * SIZE;
        backdrop = 32 - 24 * k;
        strcpy(corner, "agora");
        show(paint_notice);
    } else if (phone.passkey >= 0 && phone.connected) {
        snprintf(digits, sizeof digits, "%06d", phone.passkey);
        show(paint_passkey);
    } else if (player_digits >= 0) {
        snprintf(digits, sizeof digits, "%04d", player_digits);
        show(paint_player_code);
    } else if (pair_open && !phone.connected) {
        show(screen_pair);
    } else if (pair_open || now < thanks_until || (phone.connected && !phone.ready && !phone.known)) {
        title = phone.ready ? "iPhone ligado!" : "Quase lá", detail = phone.ready ? "Os avisos chegam aqui" : "No iPhone, toque em Permitir";
        show(paint_message);
    } else if (now < hello_until) {
        title = "Conectado!", detail = net.ip;
        show(paint_message);
    } else if (setting_up && net.trying) {
        title = "Conectando…", detail = net.ssid;
        show(paint_message);
    } else if (setting_up) {
        show(net.phone ? screen_setup_open : paint_join);
    } else if (view == last) {
        show(paint_info);
    } else if (view && notices_get(view - 1, &notice)) {
        lift = 0, backdrop = 8;
        snprintf(corner, sizeof corner, "%d/%d", view, count);
        show(paint_notice);
    } else if (view) {
        title = "Nenhum aviso", detail = phone.ready ? "iPhone ligado" : phone.connected ? "Permita os avisos no iPhone" : "iPhone fora do alcance";
        show(paint_message);
    } else if (music.on) {
        on_music = true;
        int second = music.position;
        bool changed = !was_music || music.serial != music_serial || second != music_second;
        if (lyrics && music.playing && words_get(music.position * 1000, &words)) {
            float left = 1 - words.since_ms / 280.0f;  // a new line rises into place
            rise = left > 0 && words.line >= 0 ? 34 * left * left : 0;
            changed |= words.line != shown_line || rise || last_rise;
            shown_line = words.line, last_rise = rise;
            if (changed) show(paint_words);
        } else {
            changed |= shown_line != -2;
            shown_line = -2;
            if (changed) show(paint_music);
        }
        if (!changed) vTaskDelay(pdMS_TO_TICKS(20));  // still picture
        music_serial = music.serial, music_second = second;
    } else if (invite) {
        show(screen_pair);
    } else {
        reef_step(now / 1000, esp_random());
        show(reef_paint);
        int spent = (esp_timer_get_time() - now) / 1000;
        if (spent < 33) vTaskDelay(pdMS_TO_TICKS(33 - spent));  // 30 frames a second are enough
    }
    was_music = on_music;
    set_backlight(is_night() ? settings.night_bright : settings.bright);
}

static void animate(void *a) {
    int64_t mark = esp_timer_get_time();
    for (int frames = 0;;) {
        vTaskDelay(1);  // lets the idle task run
        xSemaphoreTake(lock, portMAX_DELAY);
        int64_t now = esp_timer_get_time();
        if (now >= resume_at) {
            draw_frame(now);
            frames++;
        }
        xSemaphoreGive(lock);
        now = esp_timer_get_time();
        if (now - mark >= 1000000) {
            fps = frames * 1000000LL / (now - mark);
            frames = 0;
            mark = now;
        }
    }
}

static esp_err_t start(void) {
    ESP_RETURN_ON_ERROR(init(), TAG, "init");
    for (int i = 0; i < 2; i++) strips[i] = heap_caps_malloc(SIZE * STRIP * 2, MALLOC_CAP_DMA);
    ESP_RETURN_ON_FALSE(strips[0] && strips[1], ESP_ERR_NO_MEM, TAG, "buffers");
    show(paint_black);
    return xTaskCreatePinnedToCore(animate, "display", 3584, NULL, 1, NULL, 1) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

void display_start(void) { error = start(); }

esp_err_t display_error(void) { return error; }

void display_hold(int seconds) {
    if (!lock) return;
    xSemaphoreTake(lock, portMAX_DELAY);  // waits for the frame being drawn
    resume_at = seconds ? esp_timer_get_time() + seconds * 1000000LL : 0;
    xSemaphoreGive(lock);
}

void display_touch(int taps) { touched = taps; }

int display_fps(void) { return fps; }
