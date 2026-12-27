#include "feedback.h"

#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "sdkconfig.h"

#define LED_PIN CONFIG_CF_LED_GPIO
#define BUZZER_PIN CONFIG_CF_BUZZER_GPIO

static QueueHandle_t s_queue;
static volatile bool s_set_up;
static volatile bool s_session;
static volatile bool s_online;

static void led(int on)
{
    if (LED_PIN >= 0) gpio_set_level(LED_PIN, on);
}

static void buzzer(int on)
{
    if (BUZZER_PIN >= 0) gpio_set_level(BUZZER_PIN, on);
}

static void pulse(int led_on, int buzz, int ms)
{
    led(led_on);
    buzzer(buzz);
    vTaskDelay(pdMS_TO_TICKS(ms));
    led(0);
    buzzer(0);
}

static void gap(int ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms));
}

static void play(feedback_t f)
{
    switch (f) {
    case FEEDBACK_READ:
        pulse(1, 1, 60);
        break;
    case FEEDBACK_OK:
        led(1);
        pulse(1, 1, 90);
        led(1);
        gap(90);
        pulse(1, 1, 90);
        led(1);
        gap(600);
        led(0);
        break;
    case FEEDBACK_ALREADY:
        led(1);
        for (int i = 0; i < 3; i++) {
            if (i) gap(90);
            pulse(1, 1, 70);
            led(1);
        }
        gap(600);
        led(0);
        break;
    case FEEDBACK_SAVED:
        pulse(1, 1, 150);
        gap(200);
        pulse(1, 0, 150);
        break;
    case FEEDBACK_REFUSED:
        buzzer(1);
        for (int i = 0; i < 4; i++) {
            led(1);
            gap(80);
            led(0);
            gap(80);
        }
        buzzer(0);
        break;
    }
}

static void task(void *arg)
{
    (void)arg;
    TickType_t last = xTaskGetTickCount();
    for (;;) {
        feedback_t f;
        if (xQueueReceive(s_queue, &f, pdMS_TO_TICKS(100)) == pdTRUE) {
            play(f);
            last = xTaskGetTickCount();
            continue;
        }
        /* Status blink every 2 s while idle. */
        if (xTaskGetTickCount() - last < pdMS_TO_TICKS(2000)) continue;
        last = xTaskGetTickCount();
        if (s_session) {
            pulse(1, 0, 500);
        } else if (!s_set_up) {
            pulse(1, 0, 80);
            gap(120);
            pulse(1, 0, 80);
        } else if (!s_online) {
            pulse(1, 0, 40);
        }
    }
}

void feedback_init(void)
{
    uint64_t mask = 0;
    if (LED_PIN >= 0) mask |= 1ULL << LED_PIN;
    if (BUZZER_PIN >= 0) mask |= 1ULL << BUZZER_PIN;
    if (mask) {
        gpio_config_t io = {.pin_bit_mask = mask, .mode = GPIO_MODE_OUTPUT};
        gpio_config(&io);
    }
    led(0);
    buzzer(0);
    s_queue = xQueueCreate(8, sizeof(feedback_t));
    xTaskCreate(task, "feedback", 2048, NULL, 3, NULL);
}

void feedback_play(feedback_t f)
{
    if (s_queue) xQueueSend(s_queue, &f, 0);
}

void feedback_set_status(bool set_up, bool session, bool online)
{
    s_set_up = set_up;
    s_session = session;
    s_online = online;
}
