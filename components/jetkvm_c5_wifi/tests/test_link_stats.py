#!/usr/bin/env python3
from pathlib import Path
import re
import subprocess
import tempfile


COMPONENT = Path(__file__).resolve().parents[1]
SOURCE = (COMPONENT / "jetkvm_c5_wifi.c").read_text()
HEADER = (COMPONENT / "include" / "jetkvm_c5_wifi.h").read_text()

assert "#define C5_STATUS_UPDATE_MS 10000U" in SOURCE

structure = re.search(r"typedef struct \{[^}]*\} jetkvm_wifi_link_stats_t;", HEADER)[0]


def function(signature, start_from=0):
    start = SOURCE.index(signature, start_from)
    pos = SOURCE.index("{", start) + 1
    depth = 1
    while depth:
        depth += (SOURCE[pos] == "{") - (SOURCE[pos] == "}")
        pos += 1
    return SOURCE[start:pos] + "\n"


wifi_branch = SOURCE[:SOURCE.rindex("\n#else\n")]
eth_branch = SOURCE[SOURCE.rindex("\n#else\n"):]

STUB = r"""
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef int esp_err_t;
typedef uint32_t TickType_t;
#define ESP_OK 0
#define ESP_FAIL (-1)
#define portENTER_CRITICAL(x) ((void)(x))
#define portEXIT_CRITICAL(x) ((void)(x))
#define pdTICKS_TO_MS(t) (t)
#define ESP_LOGI log_off

typedef enum {
    WIFI_BW20 = 1,
    WIFI_BW40 = 2,
    WIFI_BW80 = 3,
    WIFI_BW160 = 4,
    WIFI_BW80_BW80 = 5,
} wifi_bandwidth_t;

typedef struct {
    uint8_t ssid[33];
    uint8_t primary;
    int8_t rssi;
    uint32_t phy_11b: 1;
    uint32_t phy_11g: 1;
    uint32_t phy_11n: 1;
    uint32_t phy_11a: 1;
    uint32_t phy_11ac: 1;
    uint32_t phy_11ax: 1;
    wifi_bandwidth_t bandwidth;
} wifi_ap_record_t;

static const char *TAG = "test";
static int s_settings_lock;
static struct {
    uint8_t channel;
    int8_t rssi;
    char ssid[33];
} s_wifi_settings;

static bool s_c5_wifi_ready;
static bool s_station_associated;
static bool s_station_connected;
static bool s_ap_active;
static bool s_scan_active;
static bool s_link_details_paused;
static uint16_t s_disconnect_reason;
static uint32_t s_station_connects;
static uint32_t s_station_disconnects;
static uint32_t s_link_refresh_failures;
static bool s_link_sampled;
static uint8_t s_link_bandwidth_mhz;
static char s_link_phy_mode[8];
static TickType_t s_link_sampled_at;

static TickType_t fake_ticks;
static esp_err_t fake_ap_err;
static wifi_ap_record_t fake_ap;
static int ap_queries;

static TickType_t xTaskGetTickCount(void) { return fake_ticks; }
static void log_off(const char *t, const char *f, ...) { (void)t; (void)f; }
static const char *esp_err_to_name(esp_err_t e) { (void)e; return "ESP_OK"; }
static esp_err_t esp_wifi_get_max_tx_power(int8_t *power) { *power = 80; return ESP_OK; }
static void jetkvm_board_network_set_wifi_details(const uint8_t *s, size_t n, int8_t r)
{
    (void)s; (void)n; (void)r;
}
static esp_err_t esp_wifi_sta_get_ap_info(wifi_ap_record_t *ap)
{
    ++ap_queries;
    if (fake_ap_err != ESP_OK) return fake_ap_err;
    *ap = fake_ap;
    return ESP_OK;
}
"""

TEST = r"""
static void eth_get_link_stats(jetkvm_wifi_link_stats_t *stats);

int main(void)
{
    jetkvm_wifi_link_stats_t s;
    memset(&s, 0xff, sizeof(s));
    eth_get_link_stats(&s);
    assert(!s.supported && !s.ready && !s.connected && !s.link_sampled);

    s_c5_wifi_ready = true;
    s_station_associated = true;
    s_station_connected = true;
    s_station_connects = 1;
    jetkvm_c5_wifi_get_link_stats(&s);
    assert(s.supported && s.ready && s.associated && s.connected);
    assert(!s.link_sampled && s.channel == 0 && s.rssi_dbm == 0);
    assert(ap_queries == 0);

    fake_ticks = 1000;
    fake_ap = (wifi_ap_record_t){
        .ssid = "bench",
        .primary = 149,
        .rssi = -52,
        .phy_11a = 1,
        .phy_11n = 1,
        .phy_11ac = 1,
        .phy_11ax = 1,
        .bandwidth = WIFI_BW80,
    };
    c5_refresh_link_details();
    assert(ap_queries == 1);

    fake_ticks = 1350;
    jetkvm_c5_wifi_get_link_stats(&s);
    assert(ap_queries == 1);
    assert(s.link_sampled);
    assert(s.channel == 149);
    assert(s.bandwidth_mhz == 80);
    assert(s.rssi_dbm == -52);
    assert(strcmp(s.phy_mode, "11ax") == 0);
    assert(s.sample_age_ms == 350);
    assert(s.link_refresh_failures == 0);

    fake_ap_err = ESP_FAIL;
    fake_ticks = 2000;
    c5_refresh_link_details();
    jetkvm_c5_wifi_get_link_stats(&s);
    assert(s.link_refresh_failures == 1);
    assert(s.link_sampled && s.sample_age_ms == 1000);

    s_scan_active = true;
    c5_refresh_link_details();
    assert(ap_queries == 2);
    s_scan_active = false;

    s_station_connected = false;
    s_station_associated = false;
    s_station_disconnects = 1;
    s_disconnect_reason = 201;
    c5_clear_link_sample_locked();
    jetkvm_c5_wifi_get_link_stats(&s);
    assert(!s.connected && !s.associated && !s.link_sampled);
    assert(s.channel == 0 && s.bandwidth_mhz == 0 && s.rssi_dbm == 0);
    assert(s.phy_mode[0] == '\0' && s.sample_age_ms == 0);
    assert(s.connects == 1 && s.disconnects == 1 && s.last_disconnect_reason == 201);

    puts("C5 Wi-Fi cached link stats: PASS");
    return 0;
}
"""

eth_fn = eth_branch[eth_branch.index("void jetkvm_c5_wifi_get_link_stats("):]
eth_fn = eth_fn[:eth_fn.index("\n}\n") + 3].replace(
    "void jetkvm_c5_wifi_get_link_stats(",
    "static void eth_get_link_stats(",
)

wifi_fns = (
    function("static void c5_clear_link_sample_locked(")
    + function("static uint8_t c5_ap_bandwidth_mhz(")
    + function("static const char *c5_ap_phy_mode(")
    + function("static void c5_refresh_link_details(")
    + wifi_branch[wifi_branch.index("void jetkvm_c5_wifi_get_link_stats("):]
)

with tempfile.TemporaryDirectory(prefix="c5-wifi-link-stats-") as directory:
    temp = Path(directory)
    (temp / "test.c").write_text(STUB + "\n" + structure + "\n" + wifi_fns + "\n" + eth_fn + "\n" + TEST)
    subprocess.run(
        ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
         str(temp / "test.c"), "-o", str(temp / "test")],
        check=True,
    )
    subprocess.run([str(temp / "test")], check=True)
