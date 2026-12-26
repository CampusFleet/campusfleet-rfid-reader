/*
 * CampusFleet RFID reader: ESP32 + MFRC522 at the bus door. Students tap their card; the reader sends the tap,
 * signed with its own device key, to CampusFleet, which marks the student on their own booked bus.
 * Set up over USB from the engineer portal (docs/PROTOCOL.md); no settings are compiled into the firmware.
 */
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"

#include "clock.h"
#include "config.h"
#include "feedback.h"
#include "identity.h"
#include "link.h"
#include "reader.h"
#include "taps.h"
#include "uplink.h"
#include "wifi.h"

static const char *TAG = "main";

static void on_card(const uint8_t *uid, uint8_t uid_len, uint8_t sak, uint16_t atqa)
{
    if (link_session_active()) {
        /* Setup screen connected: report the card there only (testing, giving cards to students). */
        link_send_card(uid, uid_len, sak, atqa);
        feedback_play(FEEDBACK_READ);
        return;
    }
    if (!config_is_set_up()) {
        feedback_play(FEEDBACK_REFUSED);
        return;
    }
    uint32_t seq = 0;
    if (taps_add(uid, uid_len, clock_now_ms(), clock_uptime_ms(), &seq) != ESP_OK) {
        feedback_play(FEEDBACK_REFUSED);
        return;
    }
    /* Online: the server's answer plays OK or refused. Offline: tell the rider the tap is saved. */
    feedback_play(wifi_connected() ? FEEDBACK_READ : FEEDBACK_SAVED);
    uplink_notify();
}

static esp_err_t storage_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        /* Layout from another firmware (e.g. the old Arduino sketch): start clean. */
        ESP_LOGW(TAG, "NVS layout changed, erasing");
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    return err;
}

void app_main(void)
{
    ESP_ERROR_CHECK(storage_init());
    clock_init();
    feedback_init();
    ESP_ERROR_CHECK(config_init());
    ESP_ERROR_CHECK(wifi_init());     /* before identity: the radio makes the RNG truly random */
    ESP_ERROR_CHECK(identity_init());
    ESP_ERROR_CHECK(taps_init());
    link_start();
    reader_start(on_card);
    uplink_start();
    if (config_has_wifi()) wifi_use_saved();

    for (;;) {
        feedback_set_status(config_is_set_up(), link_session_active(), wifi_connected() && uplink_server_ok());
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}
