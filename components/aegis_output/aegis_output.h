#pragma once

#include <stdbool.h>
#include "esp_err.h"

esp_err_t aegis_output_init(void);

void aegis_output_set_led(bool on);
void aegis_output_set_buzzer(bool on);
void aegis_output_all_off(void);