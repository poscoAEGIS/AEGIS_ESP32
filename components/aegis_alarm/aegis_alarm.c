#include "aegis_alarm.h"

#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#include "aegis_common.h"
#include "aegis_config.h"
#include "aegis_output.h"

typedef enum {
    BUZZER_NONE,
    BUZZER_PERIODIC,
    BUZZER_PULSE,
    BUZZER_CONTINUOUS,
} buzzer_mode_t;

static const char *TAG = "alarm";

typedef struct {
    bool active;
    bool led_on;
    bool buzzer_on;
    /* Set only after the button silences a running alert. For MANUAL_INHIBIT_MS it
     * blocks QoS 1 redelivery of that one event_id; every other alert (e.g. a new
     * fall) and the server's later re-alert of the same event still sound. */
    bool inhibited;
    bool repeat;
    uint8_t priority;
    buzzer_mode_t buzzer_mode;
    unsigned pulse_count;
    int64_t deadline_ms;
    int64_t led_phase_ms;
    int64_t buzzer_phase_ms;
    int64_t inhibit_until_ms;
    int64_t led_on_ms;
    int64_t led_off_ms;
    int64_t buzzer_on_ms;
    int64_t buzzer_off_ms;
    char event_id[48];
    char type[24];
    char zone_id[32];
    char silenced_event_id[48];
} alarm_state_t;

static alarm_state_t s_alarm = {.event_id = "none", .type = "none", .zone_id = "-"};
static QueueHandle_t s_alert_queue;

/* "fall" always uses the level-3 pattern, so it must also rank as level 3. */
static uint8_t alert_priority(const aegis_alert_command_t *command)
{
    return strcmp(command->type, "fall") == 0 ? 3 : command->level;
}

static bool event_is_current(const aegis_alert_command_t *command)
{
    return s_alarm.active && command->event_id[0] != '\0' &&
           strcmp(s_alarm.event_id, command->event_id) == 0;
}

static void alarm_stop(bool manual)
{
    bool was_active = s_alarm.active;
    s_alarm.active = false;
    s_alarm.led_on = false;
    s_alarm.buzzer_on = false;
    aegis_output_all_off();

    /* Pressing the button with nothing sounding must not mute anything. */
    if (manual && was_active) {
        s_alarm.inhibited = true;
        s_alarm.inhibit_until_ms = aegis_now_ms() + MANUAL_INHIBIT_MS;
        memcpy(s_alarm.silenced_event_id, s_alarm.event_id, sizeof(s_alarm.silenced_event_id));
    } else if (manual) {
        ESP_LOGI(TAG, "Stop button pressed with no active alert; nothing silenced");
    }
    if (was_active) {
        ESP_LOGI(TAG, "Alert stopped: event=%s reason=%s", s_alarm.event_id,
                 manual ? "button" : "duration_elapsed");
    }
}

static void set_buzzer_mode(buzzer_mode_t mode, int64_t on_ms, int64_t off_ms)
{
    s_alarm.buzzer_mode = mode;
    s_alarm.buzzer_on_ms = on_ms;
    s_alarm.buzzer_off_ms = off_ms;
}

static void configure_pattern(const aegis_alert_command_t *command)
{
    /* Unknown types use this level-based default instead of suppressing an alert. */
    s_alarm.led_on_ms = 500;
    s_alarm.led_off_ms = 500;
    set_buzzer_mode(command->level == 1 ? BUZZER_NONE : BUZZER_PERIODIC, 500, 500);

    if (strcmp(command->type, "fall") == 0 || command->level == 3) {
        s_alarm.led_on_ms = INT64_MAX;
        s_alarm.led_off_ms = 0;
        set_buzzer_mode(BUZZER_CONTINUOUS, INT64_MAX, 0);
    } else if (strcmp(command->type, "proximity") == 0) {
        s_alarm.led_on_ms = 200;
        s_alarm.led_off_ms = 200;
        set_buzzer_mode(command->level == 1 ? BUZZER_NONE : BUZZER_PERIODIC, 200, 200);
    } else if (strcmp(command->type, "zone_intrusion") == 0) {
        s_alarm.led_on_ms = 500;
        s_alarm.led_off_ms = 500;
        set_buzzer_mode(command->level == 1 ? BUZZER_NONE : BUZZER_PERIODIC, 500, 500);
    } else if (strcmp(command->type, "no_helmet") == 0) {
        s_alarm.led_on_ms = 1000;
        s_alarm.led_off_ms = 1000;
        set_buzzer_mode(command->level == 1 ? BUZZER_NONE : BUZZER_PULSE, 200, 200);
        s_alarm.pulse_count = command->repeat ? 2 : 1;
    } else if (strcmp(command->type, "manual") == 0) {
        s_alarm.led_on_ms = 1000;
        s_alarm.led_off_ms = 1000;
        set_buzzer_mode(command->level == 3 ? BUZZER_CONTINUOUS : BUZZER_NONE, INT64_MAX, 0);
    }

    if (command->repeat && s_alarm.led_on_ms != INT64_MAX) {
        s_alarm.led_on_ms /= 2;
        s_alarm.led_off_ms /= 2;
    }
}

static void alarm_start(const aegis_alert_command_t *command, int64_t now_ms)
{
    /* Only the event the operator just silenced stays quiet (its QoS 1 duplicates).
     * A different event_id is a new hazard and must sound, whatever its level. */
    if (s_alarm.inhibited && strcmp(s_alarm.silenced_event_id, command->event_id) == 0) {
        ESP_LOGW(TAG, "Duplicate of silenced alert ignored: event=%s", command->event_id);
        return;
    }

    unsigned duration_s = command->duration_s == 0 ? DEFAULT_DURATION_S : command->duration_s;
    if (duration_s > MAX_DURATION_S) {
        duration_s = MAX_DURATION_S;
    }

    /* QoS 1 can redeliver an alert. Extend its deadline but preserve its phase. */
    if (event_is_current(command)) {
        s_alarm.deadline_ms = now_ms + (int64_t)duration_s * 1000;
        ESP_LOGI(TAG, "Alert extended without restart: event=%s duration=%us",
                 s_alarm.event_id, duration_s);
        return;
    }

    /* Never let a lower-level alert silence a running higher-level one (e.g. fall). */
    uint8_t priority = alert_priority(command);
    if (s_alarm.active && priority < s_alarm.priority) {
        ESP_LOGW(TAG, "Alert ignored, lower priority than active: event=%s level=%u < %u",
                 command->event_id, priority, s_alarm.priority);
        return;
    }

    aegis_copy_sanitized(s_alarm.event_id, sizeof(s_alarm.event_id), command->event_id, "unknown");
    aegis_copy_sanitized(s_alarm.type, sizeof(s_alarm.type), command->type, "unknown");
    aegis_copy_sanitized(s_alarm.zone_id, sizeof(s_alarm.zone_id), command->zone_id, "-");
    s_alarm.repeat = command->repeat;
    s_alarm.priority = priority;
    s_alarm.deadline_ms = now_ms + (int64_t)duration_s * 1000;
    configure_pattern(command);

    s_alarm.active = true;
    s_alarm.led_on = true;
    s_alarm.led_phase_ms = now_ms;
    s_alarm.buzzer_on = s_alarm.buzzer_mode != BUZZER_NONE;
    s_alarm.buzzer_phase_ms = now_ms;
    aegis_output_set_led(true);
    aegis_output_set_buzzer(s_alarm.buzzer_on);
    ESP_LOGI(TAG, "Alert started: event=%s type=%s level=%u duration=%us repeat=%d",
             s_alarm.event_id, s_alarm.type, command->level, duration_s, command->repeat);
}

esp_err_t aegis_alarm_init(void)
{
    s_alert_queue = xQueueCreate(12, sizeof(aegis_alert_command_t));
    if (s_alert_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }

    /* GPIO34 is input-only: use the external 10k pull-up and button-to-GND. */
    gpio_config_t button = {
        .pin_bit_mask = 1ULL << PIN_BUTTON_STOP,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&button), TAG, "button init failed");
    return aegis_output_init();
}

bool aegis_alarm_post_alert(const aegis_alert_command_t *command)
{
    return s_alert_queue != NULL && xQueueSend(s_alert_queue, command, 0) == pdTRUE;
}

static void tick_button(int64_t now_ms)
{
    static int last_raw = 1;
    static int stable = 1;
    static int64_t changed_ms;

    int raw = gpio_get_level(PIN_BUTTON_STOP);
    if (raw != last_raw) {
        last_raw = raw;
        changed_ms = now_ms;
    } else if (raw != stable && now_ms - changed_ms >= BUTTON_DEBOUNCE_MS) {
        stable = raw;
        if (stable == 0) {
            alarm_stop(true);
        }
    }
}

static void tick_led(int64_t now_ms)
{
    if (s_alarm.led_on_ms == INT64_MAX) {
        return;
    }

    int64_t duration_ms = s_alarm.led_on ? s_alarm.led_on_ms : s_alarm.led_off_ms;
    if (now_ms - s_alarm.led_phase_ms >= duration_ms) {
        s_alarm.led_phase_ms = now_ms;
        s_alarm.led_on = !s_alarm.led_on;
        aegis_output_set_led(s_alarm.led_on);
    }
}

static void tick_buzzer(int64_t now_ms)
{
    if (s_alarm.buzzer_mode == BUZZER_NONE || s_alarm.buzzer_mode == BUZZER_CONTINUOUS) {
        return;
    }

    int64_t duration_ms = s_alarm.buzzer_on ? s_alarm.buzzer_on_ms : s_alarm.buzzer_off_ms;
    if (now_ms - s_alarm.buzzer_phase_ms < duration_ms) {
        return;
    }

    s_alarm.buzzer_phase_ms = now_ms;
    if (s_alarm.buzzer_mode == BUZZER_PULSE && s_alarm.buzzer_on) {
        --s_alarm.pulse_count;
        if (s_alarm.pulse_count == 0) {
            s_alarm.buzzer_mode = BUZZER_NONE;
            s_alarm.buzzer_on = false;
            aegis_output_set_buzzer(false);
            return;
        }
    }
    s_alarm.buzzer_on = !s_alarm.buzzer_on;
    aegis_output_set_buzzer(s_alarm.buzzer_on);
}

void aegis_alarm_tick(void)
{
    int64_t now_ms = aegis_now_ms();
    aegis_alert_command_t command;
    while (xQueueReceive(s_alert_queue, &command, 0) == pdTRUE) {
        alarm_start(&command, now_ms);
    }

    tick_button(now_ms);
    if (s_alarm.inhibited && now_ms >= s_alarm.inhibit_until_ms) {
        s_alarm.inhibited = false;
        s_alarm.silenced_event_id[0] = '\0';
    }
    if (!s_alarm.active) {
        return;
    }
    if (now_ms >= s_alarm.deadline_ms) {
        alarm_stop(false);
        return;
    }

    tick_led(now_ms);
    tick_buzzer(now_ms);
}

void aegis_alarm_status_json(char *out, size_t out_size)
{
    snprintf(out, out_size,
             "{\"device\":\"%s\",\"online\":true,\"uptime_s\":%lld,\"last_alert\":null}",
             AEGIS_DEVICE_ID, (long long)(aegis_now_ms() / 1000));
}
