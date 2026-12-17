#include "jetkvm_screen_mac_faces.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint16_t s_fb[JETKVM_MAC_FACE_WIDTH * JETKVM_MAC_FACE_HEIGHT];

static int count_non_bg(const uint16_t *fb, uint16_t bg, int x0, int y0, int x1, int y1)
{
    int n = 0;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            if (fb[y * 240 + x] != bg) {
                ++n;
            }
        }
    }
    return n;
}

static void write_ppm(const char *path, const uint16_t *fb)
{
    FILE *fp = fopen(path, "wb");
    if (!fp) return;
    fprintf(fp, "P6\n240 240\n255\n");
    for (int i = 0; i < 240 * 240; ++i) {
        uint16_t p = fb[i];
        uint8_t rgb[3] = {
            (uint8_t)(((p >> 11) & 0x1FU) * 255U / 31U),
            (uint8_t)(((p >> 5) & 0x3FU) * 255U / 63U),
            (uint8_t)((p & 0x1FU) * 255U / 31U),
        };
        fwrite(rgb, 1, 3, fp);
    }
    fclose(fp);
}

int main(int argc, char **argv)
{
    const char *out_dir = argc > 1 ? argv[1] : NULL;
    assert(jetkvm_mac_face_from_name("pulse") == JETKVM_MAC_FACE_PULSE);
    assert(jetkvm_mac_face_from_name("mac_twin_dials") == JETKVM_MAC_FACE_TWIN_DIALS);
    assert(jetkvm_mac_face_from_name("channels") == JETKVM_MAC_FACE_CHANNELS);
    assert(jetkvm_mac_face_from_name("traffic") == JETKVM_MAC_FACE_TRAFFIC);
    assert(jetkvm_mac_face_from_name("agent_watch") == JETKVM_MAC_FACE_AGENT_WATCH);
    assert(jetkvm_mac_face_from_name("mosaic") == JETKVM_MAC_FACE_MOSAIC);
    assert(jetkvm_mac_face_from_name("unknown") == JETKVM_MAC_FACE_NONE);

    jetkvm_screen_mac_telemetry_t t;
    memset(&t, 0, sizeof(t));
    t.cpu = 42;
    t.ram = 68;
    t.down_tenths = 124;
    t.up_tenths = 28;
    t.agents = 2;
    t.calls = 22;
    t.tick = 1;
    t.hist_count = 60;
    for (int i = 0; i < 60; ++i) {
        t.hist_cpu[i] = (uint8_t)(20 + (i * 37) % 65);
        t.hist_ram[i] = (uint8_t)(64 + (i % 8));
        t.hist_down_tenths[i] = (uint16_t)(30 + (i * 19) % 140);
        t.hist_up_tenths[i] = (uint16_t)(10 + (i * 11) % 50);
        t.hist_agents[i] = (uint8_t)((i % 15) < 5 ? 1 : 2);
        t.hist_calls[i] = (uint8_t)((i % 4) == 0 ? 2 : 0);
    }

    static const struct {
        int8_t hdmi;
        int8_t usb;
        int16_t sessions;
        uint8_t issue;
    } bar_cases[JETKVM_MAC_FACE_COUNT] = {
        { 1, 1, 0, JETKVM_LINK_ISSUE_NONE },
        { 1, 1, 1, JETKVM_LINK_ISSUE_NONE },
        { 0, 1, 0, JETKVM_LINK_ISSUE_NONE },
        { 1, 0, 0, JETKVM_LINK_ISSUE_NONE },
        { 0, 0, 0, JETKVM_LINK_ISSUE_NONE },
        { 1, 1, 2, JETKVM_LINK_ISSUE_STALE },
    };

    for (uint8_t layout = 1; layout <= JETKVM_MAC_FACE_COUNT; ++layout) {
        t.layout = layout;
        t.missing = false;
        t.port_status_set = true;
        t.hdmi_state = bar_cases[layout - 1].hdmi;
        t.usb_state = bar_cases[layout - 1].usb;
        t.sessions = bar_cases[layout - 1].sessions;
        t.link_issue = bar_cases[layout - 1].issue;
        jetkvm_screen_mac_face_render(s_fb, &t);
        uint16_t bar_bg = s_fb[0];
        uint16_t body_bg = s_fb[40 * 240 + 239];
        assert(count_non_bg(s_fb, bar_bg, 0, 0, 240, 35) > 200);
        assert(count_non_bg(s_fb, body_bg, 0, 36, 120, 138) > 150);
        assert(count_non_bg(s_fb, body_bg, 120, 36, 240, 138) > 150);
        assert(count_non_bg(s_fb, body_bg, 0, 138, 120, 240) > 150);
        assert(count_non_bg(s_fb, body_bg, 120, 138, 240, 240) > 150);
        if (out_dir != NULL) {
            char p[256];
            snprintf(p, sizeof(p), "%s/%s.ppm", out_dir, jetkvm_mac_face_name(layout));
            write_ppm(p, s_fb);
        }
    }

    t.layout = JETKVM_MAC_FACE_PULSE;
    t.missing = true;
    t.port_status_set = true;
    t.hdmi_state = -1;
    t.usb_state = -1;
    t.sessions = -1;
    t.link_issue = JETKVM_LINK_ISSUE_OFFLINE;
    jetkvm_screen_mac_face_render(s_fb, &t);
    assert(count_non_bg(s_fb, s_fb[0], 0, 0, 240, 35) > 200);
    assert(count_non_bg(s_fb, s_fb[40 * 240], 0, 36, 240, 240) > 600);
    if (out_dir != NULL) {
        char p[256];
        snprintf(p, sizeof(p), "%s/missing.ppm", out_dir);
        write_ppm(p, s_fb);
    }
    printf("Mac telemetry 240x240 face renderer host tests passed (6 layouts + missing + port bar)\n");
    return 0;
}
