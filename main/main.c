#include "esp_log.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "aegis_alarm.h"
#include "aegis_config.h"
#include "aegis_eth.h"
#include "aegis_mqtt.h"

static const char *TAG = "aegis";

/* Safety loop: outputs and emergency-stop button only. Never blocks on network. */
static void alarm_task(void *arg)
{
    (void)arg;
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));
    for (;;) {
        esp_task_wdt_reset();
        aegis_alarm_tick();
        vTaskDelay(pdMS_TO_TICKS(ALARM_TICK_MS));
    }
}

/* Network loop: reconnect and status publish may block on the MQTT client lock. */
static void mqtt_service_task(void *arg)
{
    (void)arg;
    for (;;) {
        aegis_mqtt_tick();
        vTaskDelay(pdMS_TO_TICKS(MQTT_TICK_MS));
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "AEGIS alarm board: %s", aegis_eth_board_name());
    ESP_LOGI(TAG, "static IP=%s, broker=%s", AEGIS_IP_LOCAL, AEGIS_BROKER_URI);
    ESP_ERROR_CHECK(aegis_alarm_init());
    ESP_ERROR_CHECK(aegis_eth_start());
    ESP_ERROR_CHECK(aegis_mqtt_init());
    if (xTaskCreate(alarm_task, "alarm", 4096, NULL, 10, NULL) != pdPASS ||
        xTaskCreate(mqtt_service_task, "mqtt_svc", 4096, NULL, 5, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Task creation failed; rebooting");
        esp_restart();
    }
}
