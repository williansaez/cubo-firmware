#include "apps.h"
#include "display.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "guard.h"
#include "net.h"
#include "notices.h"
#include "phone.h"
#include "player.h"
#include "nvs_flash.h"
#include "settings.h"
#include "taps.h"
#include "web.h"

#define TOUCH_PIN 16  // the touch chip drives it high while touched

static void watch_touch(void *a) {
    for (;; vTaskDelay(pdMS_TO_TICKS(10))) {
        int n = taps_feed(gpio_get_level(TOUCH_PIN));
        if (n) display_touch(n);
    }
}

void app_main(void) {
    guard_begin();
    ESP_ERROR_CHECK(nvs_flash_init());  // never erases: a failure resets into the previous firmware
    guard_load();
    settings_load();
    apps_load();
    notices_init();
    gpio_config_t g = {.pin_bit_mask = 1ULL << TOUCH_PIN, .mode = GPIO_MODE_INPUT, .pull_down_en = GPIO_PULLDOWN_ENABLE};
    if (gpio_config(&g) == ESP_OK) xTaskCreate(watch_touch, "touch", 1792, NULL, 2, NULL);
    ESP_ERROR_CHECK(player_start());  // before the screen asks for the song
    display_start();  // an error is reported in the panel; it must not stop network updates
    ESP_ERROR_CHECK(net_start(guard_confirm));
    ESP_ERROR_CHECK(web_start());
    ESP_ERROR_CHECK(phone_start());
}
