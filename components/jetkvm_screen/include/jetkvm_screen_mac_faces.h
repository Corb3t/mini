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

#define JETKVM_TELEM_PRESENCE_TRACKED (1U << 15)
#define JETKVM_TELEM_MAC_CPU          (1U << 0)
#define JETKVM_TELEM_MAC_RAM          (1U << 1)
#define JETKVM_TELEM_MAC_NET          (1U << 2)
#define JETKVM_TELEM_MAC_MCP          (1U << 3)
#define JETKVM_TELEM_BAMBU_STATE      (1U << 0)
#define JETKVM_TELEM_BAMBU_TEMPS      (1U << 1)
#define JETKVM_TELEM_BAMBU_SPOOLS     (1U << 2)
#define JETKVM_TELEM_UNRAID_HOST      (1U << 0)
#define JETKVM_TELEM_UNRAID_ARRAY     (1U << 1)
#define JETKVM_TELEM_UNRAID_DOCKER    (1U << 2)
#define JETKVM_TELEM_UNRAID_NET       (1U << 3)

typedef enum {
    JETKVM_MAC_FACE_NONE = 0,
    JETKVM_MAC_FACE_PULSE = 1,
    JETKVM_MAC_FACE_TWIN_DIALS = 2,
    JETKVM_MAC_FACE_CHANNELS = 3,
    JETKVM_MAC_FACE_TRAFFIC = 4,
    JETKVM_MAC_FACE_AGENT_WATCH = 5,
    JETKVM_MAC_FACE_MOSAIC = 6,
    JETKVM_MAC_FACE_COUNT = 6,
    JETKVM_BAMBU_FACE_BUILD_PLATE = 7,
    JETKVM_BAMBU_FACE_TIME_DIAL = 8,
    JETKVM_BAMBU_FACE_THERMALS = 9,
    JETKVM_BAMBU_FACE_SPOOL_RACK = 10,
    JETKVM_BAMBU_FACE_LAYER_STACK = 11,
    JETKVM_BAMBU_FACE_JOB_TICKET = 12,
    JETKVM_UNRAID_FACE_ARRAY_BAY = 13,
    JETKVM_UNRAID_FACE_CONTAINER_WALL = 14,
    JETKVM_UNRAID_FACE_AIRWAVES = 15,
    JETKVM_UNRAID_FACE_LOAD_RINGS = 16,
    JETKVM_UNRAID_FACE_TOPOLOGY = 17,
    JETKVM_UNRAID_FACE_STRIP_CHART = 18,
    JETKVM_NATIVE_FACE_MAX = 18,
} jetkvm_mac_face_layout_t;

typedef struct {
    char slot[4];
    char material[10];
    uint32_t color_hex;
    uint8_t level;
    bool empty;
    bool has_level;
} jetkvm_bambu_spool_t;

typedef struct {
    bool held;
    bool done;
    bool idle;
    uint8_t pct;
    uint16_t layer;
    uint16_t total_layers;
    uint16_t z_tenths;
    uint16_t nozzle_c;
    uint16_t right_c;
    uint16_t bed_c;
    uint16_t chamber_c;
    int8_t active_spool;
    int8_t humidity;
    char job[24];
    char phase[16];
    char eta[18];
    char time_str[16];
    char elapsed[16];
    char material[12];
    char source[10];
    jetkvm_bambu_spool_t spools[4];
    uint8_t hist_count;
    uint16_t hist_hot[JETKVM_MAC_HIST_LEN];
    uint16_t hist_aux[JETKVM_MAC_HIST_LEN];
    uint16_t hist_plate[JETKVM_MAC_HIST_LEN];
    uint16_t hist_air[JETKVM_MAC_HIST_LEN];
} jetkvm_bambu_telemetry_t;

typedef struct {
    char label[8];
    uint8_t pct;
    bool fault;
} jetkvm_unraid_disk_t;

typedef struct {
    bool problem;
    bool wlan_present;
    bool net_present;
    uint8_t cpu;
    uint8_t ram;
    uint8_t capacity;
    uint16_t used_tb_tenths;
    uint16_t total_tb_tenths;
    uint16_t running;
    uint16_t total_containers;
    char host[16];
    char problem_label[20];
    uint8_t disk_count;
    jetkvm_unraid_disk_t disks[4];
    uint8_t cells[16];
    uint16_t wlan_clients;
    uint16_t wlan_bands[3];
    char net_label[12];
    uint16_t down_mbps_tenths;
    uint16_t up_mbps_tenths;
    uint16_t net_bound_mbps;
    uint8_t hist_count;
    uint8_t hist_cpu[JETKVM_MAC_HIST_LEN];
    uint8_t hist_ram[JETKVM_MAC_HIST_LEN];
    uint16_t hist_rx_tenths[JETKVM_MAC_HIST_LEN];
    uint16_t hist_tx_tenths[JETKVM_MAC_HIST_LEN];
} jetkvm_unraid_telemetry_t;

/* Family union keeps struct ~680 B for 16 KB API task internal-RAM stack. */
typedef struct {
    uint8_t layout;
    bool missing;
    bool use_local_mcp;
    bool port_status_set;
    int8_t hdmi_state;
    int8_t usb_state;
    int16_t sessions;
    uint8_t link_issue;
    uint32_t tick;
    uint16_t ttl_sec;
    uint32_t age_sec;
    uint16_t present_mask;
    bool activate;
    bool force_activate;
    bool auto_switch;
    uint8_t port_bar_mode;
    uint8_t contrast_mode;
    uint8_t trace_scale_mode;
    union {
        struct {
            uint8_t cpu;
            uint8_t ram;
            uint16_t down_tenths;
            uint16_t up_tenths;
            uint8_t agents;
            uint16_t calls;
            uint8_t hist_count;
            uint8_t hist_cpu[JETKVM_MAC_HIST_LEN];
            uint8_t hist_ram[JETKVM_MAC_HIST_LEN];
            uint16_t hist_down_tenths[JETKVM_MAC_HIST_LEN];
            uint16_t hist_up_tenths[JETKVM_MAC_HIST_LEN];
            uint8_t hist_agents[JETKVM_MAC_HIST_LEN];
            uint8_t hist_calls[JETKVM_MAC_HIST_LEN];
        };
        jetkvm_bambu_telemetry_t bambu;
        jetkvm_unraid_telemetry_t unraid;
    };
} jetkvm_screen_mac_telemetry_t;

static inline bool jetkvm_is_mac_face(uint8_t layout)
{
    return layout >= JETKVM_MAC_FACE_PULSE && layout <= JETKVM_MAC_FACE_MOSAIC;
}

static inline bool jetkvm_is_bambu_face(uint8_t layout)
{
    return layout >= JETKVM_BAMBU_FACE_BUILD_PLATE && layout <= JETKVM_BAMBU_FACE_JOB_TICKET;
}

static inline bool jetkvm_is_unraid_face(uint8_t layout)
{
    return layout >= JETKVM_UNRAID_FACE_ARRAY_BAY && layout <= JETKVM_UNRAID_FACE_STRIP_CHART;
}

uint8_t jetkvm_mac_face_from_name(const char *name);
const char *jetkvm_mac_face_name(uint8_t layout);
void jetkvm_face_family_bounds(uint8_t layout, uint8_t *first_out, uint8_t *last_out);
void jetkvm_screen_port_bar_render(uint16_t *fb_rgb565, int fb_height,
                                   int8_t hdmi_state, int8_t usb_state,
                                   int16_t sessions, uint8_t link_issue);
void jetkvm_screen_mac_face_render(uint16_t *fb_rgb565,
                                   const jetkvm_screen_mac_telemetry_t *t);

#ifdef __cplusplus
}
#endif
