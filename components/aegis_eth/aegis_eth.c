#include "aegis_eth.h"

#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_eth.h"
#include "esp_event.h"
#include "esp_idf_version.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "aegis_config.h"

static const char *TAG = "eth";
static volatile bool s_link_up;
static volatile bool s_ip_ready;

static void ethernet_event_handler(void *arg, esp_event_base_t base, int32_t event_id, void *data)
{
    (void)arg;
    (void)base;
    (void)data;

    if (event_id == ETHERNET_EVENT_CONNECTED) {
        s_link_up = true;
        /* Static IP was configured before eth_start(); no DHCP event is needed. */
        s_ip_ready = true;
        ESP_LOGI(TAG, "Ethernet link up");
    } else if (event_id == ETHERNET_EVENT_DISCONNECTED || event_id == ETHERNET_EVENT_STOP) {
        s_link_up = false;
        s_ip_ready = false;
        ESP_LOGW(TAG, "Ethernet link down");
    }
}

static void ip_event_handler(void *arg, esp_event_base_t base, int32_t event_id, void *data)
{
    (void)arg;
    (void)base;
    (void)event_id;
    (void)data;
    s_ip_ready = true;
    ESP_LOGI(TAG, "Static IP ready: %s", AEGIS_IP_LOCAL);
}

static esp_err_t apply_static_ip(esp_netif_t *netif)
{
    esp_err_t err = esp_netif_dhcpc_stop(netif);
    if (err != ESP_OK && err != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STOPPED) {
        return err;
    }

    /* A typo in aegis_config.h must fail loudly, not silently boot as 0.0.0.0. */
    esp_netif_ip_info_t ip_info = {0};
    ESP_RETURN_ON_ERROR(esp_netif_str_to_ip4(AEGIS_IP_LOCAL, &ip_info.ip), TAG, "bad AEGIS_IP_LOCAL");
    ESP_RETURN_ON_ERROR(esp_netif_str_to_ip4(AEGIS_IP_GATEWAY, &ip_info.gw), TAG, "bad AEGIS_IP_GATEWAY");
    ESP_RETURN_ON_ERROR(esp_netif_str_to_ip4(AEGIS_IP_NETMASK, &ip_info.netmask), TAG, "bad AEGIS_IP_NETMASK");
    return esp_netif_set_ip_info(netif, &ip_info);
}

esp_err_t aegis_eth_start(void)
{
    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "netif init");
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(), TAG, "event loop init");

    esp_netif_config_t netif_config = ESP_NETIF_DEFAULT_ETH();
    esp_netif_t *netif = esp_netif_new(&netif_config);
    if (netif == NULL) {
        return ESP_ERR_NO_MEM;
    }

    gpio_config_t phy_power = {
        .pin_bit_mask = 1ULL << ETH_PHY_POWER_GPIO,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };

    ESP_RETURN_ON_ERROR(gpio_config(&phy_power), TAG, "PHY power GPIO init");
    gpio_set_level(ETH_PHY_POWER_GPIO, 1);
    vTaskDelay(pdMS_TO_TICKS(50));

    eth_mac_config_t mac_config = ETH_MAC_DEFAULT_CONFIG();
    eth_esp32_emac_config_t emac_config = ETH_ESP32_EMAC_DEFAULT_CONFIG();
    emac_config.clock_config.rmii.clock_mode = EMAC_CLK_OUT;
    emac_config.clock_config.rmii.clock_gpio = EMAC_CLK_OUT_180_GPIO;

    /* smi_gpio replaced smi_mdc/mdio_gpio_num in IDF 5.4; 5.3 only has the old fields. */
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 4, 0)
    emac_config.smi_gpio.mdc_num = ETH_PHY_MDC_GPIO;
    emac_config.smi_gpio.mdio_num = ETH_PHY_MDIO_GPIO;
#else
    emac_config.smi_mdc_gpio_num = ETH_PHY_MDC_GPIO;
    emac_config.smi_mdio_gpio_num = ETH_PHY_MDIO_GPIO;
#endif

    eth_phy_config_t phy_config = ETH_PHY_DEFAULT_CONFIG();
    phy_config.phy_addr = ETH_PHY_ADDR_CFG;
    phy_config.reset_gpio_num = -1;

    esp_eth_mac_t *mac = esp_eth_mac_new_esp32(&emac_config, &mac_config);
    esp_eth_phy_t *phy = esp_eth_phy_new_lan87xx(&phy_config);
    if (mac == NULL || phy == NULL) {
        return ESP_FAIL;
    }

    esp_eth_config_t eth_config = ETH_DEFAULT_CONFIG(mac, phy);
    esp_eth_handle_t eth_handle;
    ESP_RETURN_ON_ERROR(esp_eth_driver_install(&eth_config, &eth_handle), TAG, "Ethernet driver");
    ESP_RETURN_ON_ERROR(esp_netif_attach(netif, esp_eth_new_netif_glue(eth_handle)), TAG, "netif attach");
    ESP_RETURN_ON_ERROR(apply_static_ip(netif), TAG, "static IP");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID,
                                                   ethernet_event_handler, NULL), TAG, "ETH event");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP,
                                                   ip_event_handler, NULL), TAG, "IP event");
    ESP_RETURN_ON_ERROR(esp_eth_start(eth_handle), TAG, "Ethernet start");

    /* The closed LAN has no DHCP server. Address configuration is already complete. */
    s_ip_ready = true;
    return ESP_OK;
}

bool aegis_eth_link_up(void)
{
    return s_link_up;
}

bool aegis_eth_got_ip(void)
{
    return s_ip_ready;
}

const char *aegis_eth_board_name(void)
{
    return "Olimex ESP32-POE-ISO / LAN8720";
}
