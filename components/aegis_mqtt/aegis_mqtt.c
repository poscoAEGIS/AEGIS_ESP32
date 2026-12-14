#include "aegis_mqtt.h"

#include <stdio.h>
#include <string.h>

#include "cJSON.h"
#include "esp_check.h"
#include "esp_log.h"
#include "mqtt_client.h"

#include "aegis_alarm.h"
#include "aegis_common.h"
#include "aegis_config.h"
#include "aegis_eth.h"

static const char *TAG = "mqtt";
static esp_mqtt_client_handle_t s_client;
/* Written by the MQTT event task, read by the MQTT service task. */
static volatile bool s_connected;
static volatile bool s_birth_pending;
static bool s_started;
static int64_t s_next_reconnect_ms;
static int64_t s_reconnect_backoff_ms = RECONNECT_MIN_MS;
static int64_t s_last_status_ms;

/* Sanitize at parse time so duplicate detection compares identical strings. */
static void copy_json_string(char *dst, size_t dst_size, const cJSON *item)
{
    const char *src = cJSON_IsString(item) ? item->valuestring : NULL;
    aegis_copy_sanitized(dst, dst_size, src, NULL);
}

static void parse_alert_payload(const char *data, int len)
{
    if (len <= 0 || len > 1024) {
        ESP_LOGW(TAG, "Ignoring invalid payload length: %d", len);
        return;
    }

    cJSON *root = cJSON_ParseWithLength(data, (size_t)len);
    if (root == NULL || !cJSON_IsObject(root)) {
        ESP_LOGW(TAG, "Ignoring invalid alert JSON");
        cJSON_Delete(root);
        return;
    }

    aegis_alert_command_t command = {0};
    const cJSON *event_id = cJSON_GetObjectItemCaseSensitive(root, "event_id");
    const cJSON *type = cJSON_GetObjectItemCaseSensitive(root, "type");
    const cJSON *level = cJSON_GetObjectItemCaseSensitive(root, "level");
    const cJSON *zone_id = cJSON_GetObjectItemCaseSensitive(root, "zone_id");
    const cJSON *duration_s = cJSON_GetObjectItemCaseSensitive(root, "duration_s");
    const cJSON *repeat = cJSON_GetObjectItemCaseSensitive(root, "repeat");

    if (!cJSON_IsString(event_id) || event_id->valuestring == NULL || !cJSON_IsNumber(level)) {
        ESP_LOGW(TAG, "Ignoring alert without event_id or level");
        cJSON_Delete(root);
        return;
    }

    copy_json_string(command.event_id, sizeof(command.event_id), event_id);
    copy_json_string(command.type, sizeof(command.type), type);
    copy_json_string(command.zone_id, sizeof(command.zone_id), zone_id);

    /* Range-check the double before narrowing: (uint8_t)258 would become 2. */
    double level_value = level->valuedouble;
    if (level_value >= 1.0 && level_value < 4.0) {
        command.level = (uint8_t)level_value;
    } else {
        /* The server normally guarantees 1..3. Clamp malformed input to a safe alert. */
        command.level = 2;
    }

    /* Negative or missing durations fall back to the default instead of wrapping. */
    if (cJSON_IsNumber(duration_s) && duration_s->valuedouble >= 1.0) {
        double value = duration_s->valuedouble;
        command.duration_s = value > MAX_DURATION_S ? MAX_DURATION_S : (unsigned)value;
    } else {
        command.duration_s = DEFAULT_DURATION_S;
    }
    command.repeat = cJSON_IsTrue(repeat);
    cJSON_Delete(root);

    ESP_LOGI(TAG, "Alert received: event=%s type=%s level=%u duration=%us repeat=%d",
             command.event_id, command.type[0] == '\0' ? "unknown" : command.type,
             command.level, command.duration_s, command.repeat);
    if (!aegis_alarm_post_alert(&command)) {
        ESP_LOGW(TAG, "Alert queue is full");
    }
}

static void mqtt_event_handler(void *arg, esp_event_base_t base, int32_t event_id, void *data)
{
    (void)arg;
    (void)base;
    esp_mqtt_event_handle_t event = data;

    switch (event_id) {
    case MQTT_EVENT_CONNECTED:
        esp_mqtt_client_subscribe(s_client, TOPIC_ALERT, 1);
        /* Publish a birth status on the next service-task tick. */
        s_birth_pending = true;
        s_connected = true;
        ESP_LOGI(TAG, "Connected; subscribed to %s", TOPIC_ALERT);
        break;
    case MQTT_EVENT_DISCONNECTED:
        s_connected = false;
        ESP_LOGW(TAG, "Disconnected from broker");
        break;
    case MQTT_EVENT_DATA:
        /* Payloads larger than the MQTT buffer arrive in fragments; reject them. */
        if (event->current_data_offset != 0 || event->data_len != event->total_data_len) {
            ESP_LOGW(TAG, "Ignoring fragmented payload (%d bytes)", event->total_data_len);
            break;
        }
        if (event->topic_len == (int)strlen(TOPIC_ALERT) &&
            strncmp(event->topic, TOPIC_ALERT, event->topic_len) == 0) {
            parse_alert_payload(event->data, event->data_len);
        }
        break;
    default:
        break;
    }
}

esp_err_t aegis_mqtt_init(void)
{
    static char last_will[128];
    snprintf(last_will, sizeof(last_will),
             "{\"device\":\"%s\",\"online\":false,\"uptime_s\":0,\"last_alert\":null}",
             AEGIS_DEVICE_ID);

    esp_mqtt_client_config_t config = {
        .broker.address.uri = AEGIS_BROKER_URI,
        .credentials.client_id = AEGIS_DEVICE_ID,
        .session.last_will.topic = TOPIC_DEVICE_STATUS,
        .session.last_will.msg = last_will,
        .session.last_will.msg_len = strlen(last_will),
        .session.last_will.qos = 1,
        .session.last_will.retain = false,
        .session.keepalive = 15,
        .session.disable_clean_session = false,
        .network.disable_auto_reconnect = true,
        .network.timeout_ms = 3000,
    };

    s_client = esp_mqtt_client_init(&config);
    if (s_client == NULL) {
        return ESP_ERR_NO_MEM;
    }
    ESP_RETURN_ON_ERROR(esp_mqtt_client_register_event(s_client, ESP_EVENT_ANY_ID,
                                                       mqtt_event_handler, NULL), TAG, "event register");
    esp_err_t err = esp_mqtt_client_start(s_client);
    s_started = err == ESP_OK;
    return err;
}

/*
 * Must run in its own task, never in the alarm task: reconnect and publish take
 * the esp-mqtt client lock, which the MQTT task holds during a blocking connect
 * (up to network.timeout_ms). Calling them from the alarm task would freeze the
 * blink pattern and the emergency-stop button for seconds.
 */
void aegis_mqtt_tick(void)
{
    int64_t now_ms = aegis_now_ms();
    if (!s_connected && s_started && aegis_eth_link_up() && aegis_eth_got_ip() &&
        now_ms >= s_next_reconnect_ms) {
        esp_mqtt_client_reconnect(s_client);
        s_next_reconnect_ms = now_ms + s_reconnect_backoff_ms;
        s_reconnect_backoff_ms *= 2;
        if (s_reconnect_backoff_ms > RECONNECT_MAX_MS) {
            s_reconnect_backoff_ms = RECONNECT_MAX_MS;
        }
    }
    if (!s_connected) {
        return;
    }
    /* Only this task touches the 64-bit timing state, so no torn reads. */
    s_reconnect_backoff_ms = RECONNECT_MIN_MS;
    if (!s_birth_pending && now_ms - s_last_status_ms < STATUS_PERIOD_MS) {
        return;
    }

    s_birth_pending = false;
    char payload[160];
    aegis_alarm_status_json(payload, sizeof(payload));
    esp_mqtt_client_publish(s_client, TOPIC_DEVICE_STATUS, payload, 0, 0, STATUS_RETAIN);
    s_last_status_ms = now_ms;
}
