#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define JETKVM_MAC_FACE_WIDTH 240U
#define JETKVM_MAC_FACE_HEIGHT 240U
#define JETKVM_PORT_BAR_HEIGHT 36U
#define JETKVM_MAC_HIST_LEN 60U

#define JETKVM_LINK_ISSUE_NONE 0U
#define JETKVM_LINK_ISSUE_STALE 1U
#define JETKVM_LINK_ISSUE_OFFLINE 2U

typedef enum {
    JETKVM_MAC_FACE_NONE = 0,
    JETKVM_MAC_FACE_PULSE = 1,
    JETKVM_MAC_FACE_TWIN_DIALS = 2,
    JETKVM_MAC_FACE_CHANNELS = 3,
    JETKVM_MAC_FACE_TRAFFIC = 4,
    JETKVM_MAC_FACE_AGENT_WATCH = 5,
    JETKVM_MAC_FACE_MOSAIC = 6,
    JETKVM_MAC_FACE_COUNT = 6,
} jetkvm_mac_face_layout_t;

typedef struct {
    uint8_t layout;
    bool missing;
    bool use_local_mcp;
    bool port_status_set;
    int8_t hdmi_state;
    int8_t usb_state;
    int16_t sessions;
    uint8_t link_issue;
    uint8_t cpu;
    uint8_t ram;
    uint16_t down_tenths;
    uint16_t up_tenths;
    uint8_t agents;
    uint16_t calls;
    uint32_t tick;
    uint8_t hist_count;
    uint8_t hist_cpu[JETKVM_MAC_HIST_LEN];
    uint8_t hist_ram[JETKVM_MAC_HIST_LEN];
    uint16_t hist_down_tenths[JETKVM_MAC_HIST_LEN];
    uint16_t hist_up_tenths[JETKVM_MAC_HIST_LEN];
    uint8_t hist_agents[JETKVM_MAC_HIST_LEN];
    uint8_t hist_calls[JETKVM_MAC_HIST_LEN];
    uint16_t ttl_sec;
    bool activate;
} jetkvm_screen_mac_telemetry_t;

uint8_t jetkvm_mac_face_from_name(const char *name);
const char *jetkvm_mac_face_name(uint8_t layout);
void jetkvm_screen_port_bar_render(uint16_t *fb_rgb565, int fb_height,
                                   int8_t hdmi_state, int8_t usb_state,
                                   int16_t sessions, uint8_t link_issue);
void jetkvm_screen_mac_face_render(uint16_t *fb_rgb565,
                                   const jetkvm_screen_mac_telemetry_t *t);

#ifdef __cplusplus
}
#endif
