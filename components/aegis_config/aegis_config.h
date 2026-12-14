#pragma once

/*
 * Default deployment: ESP32 shares the MacBook USB Ethernet LAN (en9) with
 * the cameras and Jetson. The MacBook Mosquitto broker is 192.168.0.100.
 *
 * For a Wi-Fi / en0 deployment, set AEGIS_IP_LOCAL to an unused 192.168.1.x
 * address and AEGIS_BROKER_URI to mqtt://192.168.1.3:1883 before building.
 */
#define AEGIS_DEVICE_ID     "esp32-01"
#define AEGIS_IP_LOCAL      "192.168.0.50"
#define AEGIS_IP_GATEWAY    "0.0.0.0"
#define AEGIS_IP_NETMASK    "255.255.255.0"
#define AEGIS_BROKER_URI    "mqtt://192.168.0.100:1883"

#define TOPIC_ALERT         "aegis/alert"
#define TOPIC_DEVICE_STATUS "aegis/device/status"
#define STATUS_RETAIN       0

/* Olimex ESP32-POE-ISO LAN8720 RMII wiring. GPIO12 must remain PHY-only. */
#define ETH_PHY_ADDR_CFG    0
#define ETH_PHY_POWER_GPIO  12
#define ETH_PHY_MDC_GPIO    23
#define ETH_PHY_MDIO_GPIO   18

/* LED and active buzzer outputs. Use a transistor for loads above GPIO limits. */
#define PIN_LED_WARNING     32
#define PIN_BUZZER_WARNING  33
#define PIN_BUTTON_STOP     34
#define OUTPUT_ACTIVE_HIGH  1
/* The replacement active buzzer sounds when its SIG/IO input is HIGH. */
#define BUZZER_ACTIVE_HIGH  1

/* Alarm behavior and scheduling. */
#define DEFAULT_DURATION_S  5
#define MAX_DURATION_S      300
#define STATUS_PERIOD_MS    10000
#define ALARM_TICK_MS       20
#define MQTT_TICK_MS        100
#define WDT_TIMEOUT_S       8
#define RECONNECT_MIN_MS    1000
#define RECONNECT_MAX_MS    30000
#define BUTTON_DEBOUNCE_MS  50
/* After the stop button, ignore redelivery of that same event_id only.
 * Keep this well below the server's re-alert cooldown_s (default 30 s): the
 * server re-alerts an unresolved violation with the SAME event_id, and that
 * re-alert must sound. QoS 1 duplicates arrive within a few seconds. */
#define MANUAL_INHIBIT_MS   5000
