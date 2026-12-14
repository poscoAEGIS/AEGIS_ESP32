#include "aegis_output.h"

#include "driver/gpio.h"
#include "esp_log.h"

#include "aegis_config.h"

static const char *TAG = "output";

static int level(bool on)
{
    return on ? OUTPUT_ACTIVE_HIGH : !OUTPUT_ACTIVE_HIGH;
}

static int buzzer_level(bool on)
{
    return on ? BUZZER_ACTIVE_HIGH : !BUZZER_ACTIVE_HIGH;
}

esp_err_t aegis_output_init(void)
{
    /* Write inactive levels before enabling either output peripheral. */
    gpio_set_level(PIN_LED_WARNING, level(false));
    gpio_set_level(PIN_BUZZER_WARNING, buzzer_level(false));

    gpio_config_t output = {
        .pin_bit_mask = (1ULL << PIN_LED_WARNING) | (1ULL << PIN_BUZZER_WARNING),
        .mode = GPIO_MODE_OUTPUT,
        /* Push-pull outputs are always driven; pulls add nothing and the old
         * OUTPUT_ACTIVE_HIGH-based choice was wrong for the buzzer polarity. */
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&output);
    if (err != ESP_OK) {
        return err;
    }

    aegis_output_all_off();
    ESP_LOGI(TAG, "Outputs ready: LED=GPIO%d, active buzzer=GPIO%d, active-%s",
             PIN_LED_WARNING, PIN_BUZZER_WARNING,
             BUZZER_ACTIVE_HIGH ? "HIGH" : "LOW");
    return ESP_OK;
}

void aegis_output_set_led(bool on)
{
    gpio_set_level(PIN_LED_WARNING, level(on));
    /* DEBUG: every blink toggle at INFO floods the 115200-baud UART. */
    ESP_LOGD(TAG, "LED GPIO%d -> %s", PIN_LED_WARNING, on ? "ON" : "OFF");
}

void aegis_output_set_buzzer(bool on)
{
    int output_level = buzzer_level(on);
    gpio_set_level(PIN_BUZZER_WARNING, output_level);
    ESP_LOGD(TAG, "Buzzer GPIO%d -> %s (level=%s)", PIN_BUZZER_WARNING,
             on ? "ON" : "OFF", output_level ? "HIGH" : "LOW");
}

void aegis_output_all_off(void)
{
    aegis_output_set_led(false);
    aegis_output_set_buzzer(false);
}
