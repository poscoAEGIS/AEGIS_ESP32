#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

/* MQTT callback copies this command into the alarm task queue. */
typedef struct {
    char event_id[48];
    char type[24];
    char zone_id[32];
    uint8_t level;
    unsigned duration_s;
    bool repeat;
} aegis_alert_command_t;

esp_err_t aegis_alarm_init(void);
bool aegis_alarm_post_alert(const aegis_alert_command_t *command);
void aegis_alarm_tick(void);
void aegis_alarm_status_json(char *out, size_t out_size);
