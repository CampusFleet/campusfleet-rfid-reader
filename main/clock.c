#include "clock.h"

#include <sys/time.h>
#include <time.h>

#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"

static const char *TAG = "clock";

/* 2026-01-01T00:00:00Z: anything earlier means the clock was never set since boot. */
#define VALID_AFTER_S 1767225600LL

static bool s_sntp_started;

void clock_init(void)
{
    setenv("TZ", "UTC0", 1);
    tzset();
}

void clock_network_up(void)
{
    if (s_sntp_started) return;
    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(2, ESP_SNTP_SERVER_LIST("time.google.com", "pool.ntp.org"));
    if (esp_netif_sntp_init(&cfg) == ESP_OK) {
        s_sntp_started = true;
        ESP_LOGI(TAG, "SNTP started");
    }
}

bool clock_valid(void)
{
    return time(NULL) > VALID_AFTER_S;
}

uint64_t clock_now_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    if (tv.tv_sec <= VALID_AFTER_S) return 0;
    return (uint64_t)tv.tv_sec * 1000ULL + (uint64_t)(tv.tv_usec / 1000);
}

void clock_set_ms(uint64_t unix_ms)
{
    if (unix_ms / 1000 <= (uint64_t)VALID_AFTER_S) return;
    uint64_t now = clock_now_ms();
    uint64_t diff = now > unix_ms ? now - unix_ms : unix_ms - now;
    if (now && diff < 2000) return;
    struct timeval tv = {.tv_sec = (time_t)(unix_ms / 1000), .tv_usec = (suseconds_t)((unix_ms % 1000) * 1000)};
    settimeofday(&tv, NULL);
    ESP_LOGI(TAG, "Clock set from the server");
}

uint64_t clock_uptime_ms(void)
{
    return (uint64_t)(esp_timer_get_time() / 1000);
}
