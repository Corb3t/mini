"""Verify MQTT display/card/set handler: retained drop, error accounting,
deferral tolerance, and fleet/per-device topic matching."""
from pathlib import Path
import re
import subprocess
import tempfile
import unittest

REPO = Path(__file__).resolve().parents[3]


def function(source, name):
    m = re.search(r"static [\w \*]+?\b" + name + r"\(", source)
    if not m:
        raise AssertionError(f"missing {name}")
    i = source.index("{", m.start())
    depth = 0
    for j in range(i, len(source)):
        if source[j] == "{":
            depth += 1
        elif source[j] == "}":
            depth -= 1
            if depth == 0:
                return source[m.start():j + 1]
    raise AssertionError(f"unterminated {name}")


HARNESS = r'''
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef int esp_err_t;
#define ESP_OK 0
#define ESP_ERR_INVALID_ARG 0x102
#define ESP_ERR_INVALID_STATE 0x103
#define portMAX_DELAY 0
#define xSemaphoreTake(lock, ticks) ((void)(lock), (void)(ticks))
#define xSemaphoreGive(lock) ((void)(lock))
#define MQTT_TOPIC_CAPACITY 192U
#define JETKVM_DEVICE_ID_CAPACITY 32U

typedef struct {
    char base_topic[96];
} jetkvm_mqtt_config_t;

typedef struct {
    const char *topic;
    int topic_len;
    const char *data;
    int data_len;
    int total_data_len;
    int current_data_offset;
    bool retain;
} esp_mqtt_event_t;

static struct {
    int lock;
    jetkvm_mqtt_config_t config;
    char device_id[JETKVM_DEVICE_ID_CAPACITY];
    struct { unsigned commands_rejected; } status;
} s_mqtt;

static void jetkvm_mqtt_secure_zero(void *m, size_t n) { memset(m, 0, n); }
static bool config_snapshot(jetkvm_mqtt_config_t *c, char *id, size_t cap)
{
    *c = s_mqtt.config;
    snprintf(id, cap, "%s", s_mqtt.device_id);
    return true;
}

static esp_err_t next_ingest_result = ESP_OK;
static unsigned ingest_calls = 0U;
static size_t last_ingest_len = 0U;

static esp_err_t webrtc_transport_ingest_display_card_json(const char *json,
                                                           size_t length)
{
    (void)json;
    ingest_calls++;
    last_ingest_len = length;
    return next_ingest_result;
}
'''

MAIN = r'''
int main(void)
{
    snprintf(s_mqtt.config.base_topic, sizeof(s_mqtt.config.base_topic), "jetkvm");
    snprintf(s_mqtt.device_id, sizeof(s_mqtt.device_id), "dev123");

    const char *fleet = "jetkvm/display/card/set";
    esp_mqtt_event_t ev = {
        .topic = fleet,
        .topic_len = (int)strlen(fleet),
        .data = "{\"layout\":\"unraid_array_bay\"}",
        .data_len = 29,
        .total_data_len = 29,
        .current_data_offset = 0,
        .retain = false,
    };
    assert(fleet_topic_equals(&ev, "display/card/set"));

    handle_display_card_command(&ev);
    assert(ingest_calls == 1U);
    assert(last_ingest_len == 29U);
    assert(s_mqtt.status.commands_rejected == 0U);

    ev.retain = true;
    handle_display_card_command(&ev);
    assert(ingest_calls == 1U);
    ev.retain = false;

    next_ingest_result = ESP_ERR_INVALID_STATE;
    handle_display_card_command(&ev);
    assert(ingest_calls == 2U);
    assert(s_mqtt.status.commands_rejected == 0U);

    next_ingest_result = ESP_ERR_INVALID_ARG;
    handle_display_card_command(&ev);
    assert(ingest_calls == 3U);
    assert(s_mqtt.status.commands_rejected == 1U);

    printf("mqtt display card host test: OK\n");
    return 0;
}
'''


class MqttDisplayCardTest(unittest.TestCase):
    def test_display_card_handler_and_fleet_topic(self):
        source = (REPO / "components/jetkvm_mqtt/jetkvm_mqtt.c").read_text()
        program = "\n".join([
            HARNESS,
            function(source, "fleet_topic"),
            function(source, "fleet_topic_equals"),
            function(source, "handle_display_card_command"),
            MAIN,
        ])
        with tempfile.TemporaryDirectory() as tmp:
            c_path = Path(tmp) / "test.c"
            bin_path = Path(tmp) / "test"
            c_path.write_text(program)
            subprocess.run(
                ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", str(c_path), "-o", str(bin_path)],
                check=True,
            )
            res = subprocess.run([str(bin_path)], check=True, capture_output=True, text=True)
            self.assertIn("OK", res.stdout)


if __name__ == "__main__":
    unittest.main()
