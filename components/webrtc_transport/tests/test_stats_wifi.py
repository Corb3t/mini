#!/usr/bin/env python3
import os
from pathlib import Path
import re
import subprocess
import tempfile


COMPONENT = Path(__file__).resolve().parents[1]
REPO = COMPONENT.parents[1]
RENDERER = (COMPONENT / "webrtc_stats_json.c").read_text()
HEADER = (REPO / "components" / "jetkvm_c5_wifi" / "include" / "jetkvm_c5_wifi.h").read_text()


def between(text, start, end):
    begin = text.index(start)
    return text[begin:text.index(end, begin)]


full = between(RENDERER, "static esp_err_t stats_json_create(",
               "\nesp_err_t webrtc_stats_json_create(")
compact = RENDERER[RENDERER.index("esp_err_t webrtc_stats_json_create_bitrate("):]
assert full.count("add_wifi(root);") == 1
assert compact.count("add_wifi(root);") == 1

structure = re.search(r"typedef struct \{[^}]*\} jetkvm_wifi_link_stats_t;", HEADER)[0]


def function(signature):
    start = RENDERER.index(signature)
    pos = RENDERER.index("{", start) + 1
    depth = 1
    while depth:
        depth += (RENDERER[pos] == "{") - (RENDERER[pos] == "}")
        pos += 1
    return RENDERER[start:pos] + "\n"


PREAMBLE = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
"""

STUB = r"""
static jetkvm_wifi_link_stats_t reported;
static void jetkvm_c5_wifi_get_link_stats(jetkvm_wifi_link_stats_t *stats) { *stats = reported; }
"""

CHECKS = r"""
static char *render(void)
{
    cJSON *root = cJSON_CreateObject();
    assert(root);
    add_wifi(root);
    char *json = cJSON_PrintUnformatted(root);
    assert(json);
    cJSON_Delete(root);
    return json;
}

int main(void)
{
    reported = (jetkvm_wifi_link_stats_t){ .supported = false };
    char *json = render();
    assert(strcmp(json, "{\"wifi\":{\"supported\":false}}") == 0);
    free(json);

    reported = (jetkvm_wifi_link_stats_t){
        .supported = true,
        .ready = true,
        .associated = true,
        .connected = false,
        .scanning = true,
        .last_disconnect_reason = 201,
        .connects = 3,
        .disconnects = 4,
        .link_refresh_failures = 1,
    };
    json = render();
    assert(strcmp(json,
        "{\"wifi\":{\"supported\":true,\"ready\":true,\"associated\":true,"
        "\"connected\":false,\"accessPointActive\":false,\"scanning\":true,"
        "\"channel\":null,\"bandwidthMhz\":null,\"rssiDbm\":null,"
        "\"phyMode\":null,\"sampleAgeMs\":null,\"connects\":3,"
        "\"disconnects\":4,\"lastDisconnectReason\":201,"
        "\"linkRefreshFailures\":1}}") == 0);
    free(json);

    reported = (jetkvm_wifi_link_stats_t){
        .supported = true,
        .ready = true,
        .associated = true,
        .connected = true,
        .link_sampled = true,
        .channel = 36,
        .bandwidth_mhz = 80,
        .rssi_dbm = -58,
        .phy_mode = "11ax",
        .last_disconnect_reason = 8,
        .connects = 3000000000U,
        .disconnects = 2,
        .link_refresh_failures = 0,
        .sample_age_ms = 240,
    };
    json = render();
    assert(strcmp(json,
        "{\"wifi\":{\"supported\":true,\"ready\":true,\"associated\":true,"
        "\"connected\":true,\"accessPointActive\":false,\"scanning\":false,"
        "\"channel\":36,\"bandwidthMhz\":80,\"rssiDbm\":-58,"
        "\"phyMode\":\"11ax\",\"sampleAgeMs\":240,\"connects\":3000000000,"
        "\"disconnects\":2,\"lastDisconnectReason\":8,"
        "\"linkRefreshFailures\":0}}") == 0);
    free(json);

    puts("wifi in /webrtc/stats: PASS");
    return 0;
}
"""

cjson = REPO / "managed_components/espressif__cjson/cJSON"
if not (cjson / "cJSON.h").is_file():
    idf = Path(os.environ.get("IDF_PATH", str(Path.home() / "esp/esp-idf")))
    cjson = idf / "components/json/cJSON"

with tempfile.TemporaryDirectory(prefix="webrtc-stats-wifi-") as directory:
    temp = Path(directory)
    (temp / "test.c").write_text(PREAMBLE + structure + "\n" + STUB + function("static void add_wifi(") + CHECKS)
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
                    "-I", str(cjson), str(temp / "test.c"), str(cjson / "cJSON.c"),
                    "-o", str(temp / "test"), "-lm"], check=True)
    subprocess.run([str(temp / "test")], check=True)
