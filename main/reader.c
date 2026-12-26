#include "reader.h"

#include <string.h>

#include "driver/rc522_spi.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "rc522.h"
#include "rc522_picc.h"
#include "sdkconfig.h"

static const char *TAG = "reader";

#define SAME_CARD_COOLDOWN_US (3 * 1000 * 1000)

static reader_card_cb s_on_card;
static rc522_driver_handle_t s_driver;
static rc522_handle_t s_scanner;
static volatile bool s_ok;
static uint8_t s_last_uid[RC522_PICC_UID_SIZE_MAX];
static uint8_t s_last_len;
static int64_t s_last_at;

static spi_bus_config_t s_bus = {
    .miso_io_num = CONFIG_CF_RC522_MISO_GPIO,
    .mosi_io_num = CONFIG_CF_RC522_MOSI_GPIO,
    .sclk_io_num = CONFIG_CF_RC522_SCK_GPIO,
    .quadwp_io_num = -1,
    .quadhd_io_num = -1,
};

static rc522_spi_config_t s_spi = {
    .host_id = SPI3_HOST, /* VSPI: the usual ESP32 DevKit pins 18 / 19 / 23 */
    .bus_config = &s_bus,
    .dev_config = {.spics_io_num = CONFIG_CF_RC522_SDA_GPIO},
    .rst_io_num = CONFIG_CF_RC522_RST_GPIO,
};

static void on_state(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)base;
    (void)id;
    const rc522_picc_state_changed_event_t *e = data;
    const rc522_picc_t *picc = e->picc;
    if (picc->state != RC522_PICC_STATE_ACTIVE) return;
    uint8_t len = picc->uid.length;
    if (len < RC522_PICC_UID_SIZE_MIN || len > RC522_PICC_UID_SIZE_MAX) return;
    int64_t now = esp_timer_get_time();
    if (len == s_last_len && memcmp(picc->uid.value, s_last_uid, len) == 0 && now - s_last_at < SAME_CARD_COOLDOWN_US) return;
    memcpy(s_last_uid, picc->uid.value, len);
    s_last_len = len;
    s_last_at = now;
    uint16_t atqa = picc->atqa.source;
    if (s_on_card) s_on_card(picc->uid.value, len, picc->sak, atqa);
}

static void start_task(void *arg)
{
    (void)arg;
    for (;;) {
        if (rc522_start(s_scanner) == ESP_OK) {
            s_ok = true;
            ESP_LOGI(TAG, "RC522 ready");
            break;
        }
        ESP_LOGW(TAG, "RC522 did not answer. Check 3.3V, GND, SDA %d, SCK %d, MOSI %d, MISO %d, RST %d", CONFIG_CF_RC522_SDA_GPIO,
                 CONFIG_CF_RC522_SCK_GPIO, CONFIG_CF_RC522_MOSI_GPIO, CONFIG_CF_RC522_MISO_GPIO, CONFIG_CF_RC522_RST_GPIO);
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
    vTaskDelete(NULL);
}

void reader_start(reader_card_cb on_card)
{
    s_on_card = on_card;
    if (rc522_spi_create(&s_spi, &s_driver) != ESP_OK || rc522_driver_install(s_driver) != ESP_OK) {
        ESP_LOGE(TAG, "SPI driver for the RC522 could not start");
        return;
    }
    rc522_config_t cfg = {.driver = s_driver};
    if (rc522_create(&cfg, &s_scanner) != ESP_OK) {
        ESP_LOGE(TAG, "RC522 scanner could not start");
        return;
    }
    rc522_register_events(s_scanner, RC522_EVENT_PICC_STATE_CHANGED, on_state, NULL);
    xTaskCreate(start_task, "rc522_start", 3072, NULL, 4, NULL);
}

bool reader_ok(void)
{
    return s_ok;
}
