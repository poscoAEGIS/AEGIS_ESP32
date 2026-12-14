#pragma once

#include <stdbool.h>

#include "esp_err.h"

esp_err_t aegis_eth_start(void);
bool aegis_eth_link_up(void);
bool aegis_eth_got_ip(void);
const char *aegis_eth_board_name(void);
