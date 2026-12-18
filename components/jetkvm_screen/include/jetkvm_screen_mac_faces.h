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
#define JETKVM_TELEM_NET_LINK         (1U << 0)
#define JETKVM_TELEM_NET_TRAFFIC      (1U << 1)
#define JETKVM_TELEM_NET_WIFI         (1U << 2)
#define JETKVM_TELEM_METIC_STATE      (1U << 0)
#define JETKVM_TELEM_METIC_TEMPS      (1U << 1)
#define JETKVM_TELEM_METIC_SHOT       (1U << 2)
#define JETKVM_TELEM_METIC_PROFILE    (1U << 3)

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
    JETKVM_NET_FACE_OVERVIEW = 19,
    JETKVM_NET_FACE_BANDS = 20,
    JETKVM_METIC_FACE_MACHINE = 21,
    JETKVM_METIC_FACE_DIAL = 22,
    JETKVM_METIC_FACE_COVER = 23,
    JETKVM_METIC_FACE_GRAPH = 24,
    JETKVM_METIC_FACE_SCALE = 25,
    JETKVM_METIC_FACE_GLANCE = 26,
    JETKVM_NATIVE_FACE_MAX = 26,
} jetkvm_mac_face_layout_t;

typedef enum {
    JETKVM_METIC_STATE_OFFLINE = 0,
    JETKVM_METIC_STATE_IDLE = 1,
    JETKVM_METIC_STATE_HEATING = 2,
    JETKVM_METIC_STATE_READY = 3,
    JETKVM_METIC_STATE_PREINFUSION = 4,
    JETKVM_METIC_STATE_BREWING = 5,
    JETKVM_METIC_STATE_FINISHING = 6,
    JETKVM_METIC_STATE_COMPLETE = 7,
    JETKVM_METIC_STATE_PURGING = 8,
    JETKVM_METIC_STATE_ERROR = 9,
    JETKVM_METIC_STATE_COUNT = 10,
} jetkvm_meticulous_state_t;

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

typedef struct {
    bool online;
    bool wan_up;
    bool degraded;
    uint8_t health_pct;
    uint16_t down_mbps_tenths;
    uint16_t up_mbps_tenths;
    uint16_t latency_tenths;
    uint16_t loss_hundredths;
    uint16_t clients_total;
    uint16_t clients_2g;
    uint16_t clients_5g;
    uint16_t clients_6g;
    uint8_t aps_online;
    uint8_t aps_total;
    char gateway[18];
    char isp[18];
    uint8_t hist_count;
    uint16_t hist_down_tenths[JETKVM_MAC_HIST_LEN];
    uint16_t hist_up_tenths[JETKVM_MAC_HIST_LEN];
    uint16_t hist_latency_tenths[JETKVM_MAC_HIST_LEN];
} jetkvm_network_telemetry_t;

typedef struct {
    uint8_t state;
    uint8_t cover_id;
    bool ready_confirmed;
    bool target_reached;
    bool shot_confirmed;
    bool simulating;
    uint16_t water_temp_tenths;
    uint16_t target_temp_tenths;
    uint16_t heat_eta_sec;
    uint16_t dose_tenths;
    uint16_t target_yield_tenths;
    uint16_t weight_tenths;
    uint16_t pressure_tenths;
    uint16_t flow_tenths;
    uint16_t elapsed_tenths;
    uint16_t ratio_tenths;
    char profile[24];
    char stage[18];
    char error_msg[24];
    uint8_t hist_count;
    uint8_t hist_pressure[JETKVM_MAC_HIST_LEN];
    uint8_t hist_flow[JETKVM_MAC_HIST_LEN];
    uint16_t hist_weight_tenths[JETKVM_MAC_HIST_LEN];
} jetkvm_meticulous_telemetry_t;

typedef struct {
    uint8_t view_id;
    bool eth_up;
    bool wifi_up;
    bool cloud_up;
    bool ap_active;
    bool link_warn;
    uint8_t ai_agents;
    uint16_t ai_calls;
    uint8_t cpu_pct;
    uint8_t ram_pct;
    char ip[20];
    char hostname[20];
    char ssid[20];
    char res[16];
    char alert_title[24];
    char alert_detail[32];
} jetkvm_native_telemetry_t;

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
    uint8_t port_bar_style;
    uint8_t contrast_mode;
    uint8_t trace_scale_mode;
    uint8_t trace_range_mode;
    uint8_t theme_id;
    uint8_t view_opts;
    uint8_t native_view_id;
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
        jetkvm_network_telemetry_t net;
        jetkvm_meticulous_telemetry_t meticulous;
        jetkvm_native_telemetry_t native_dev;
    };
} jetkvm_screen_mac_telemetry_t;

_Static_assert(sizeof(jetkvm_screen_mac_telemetry_t) <= 760U,
               "jetkvm_screen_mac_telemetry_t must stay within 760 B stack budget");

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

static inline bool jetkvm_is_network_face(uint8_t layout)
{
    return layout >= JETKVM_NET_FACE_OVERVIEW && layout <= JETKVM_NET_FACE_BANDS;
}

static inline bool jetkvm_is_meticulous_face(uint8_t layout)
{
    return layout >= JETKVM_METIC_FACE_MACHINE && layout <= JETKVM_METIC_FACE_GLANCE;
}

uint8_t jetkvm_mac_face_from_name(const char *name);
const char *jetkvm_mac_face_name(uint8_t layout);
void jetkvm_face_family_bounds(uint8_t layout, uint8_t *first_out, uint8_t *last_out);
void jetkvm_screen_port_bar_render(uint16_t *fb_rgb565, int fb_height,
                                   int8_t hdmi_state, int8_t usb_state,
                                   int16_t sessions, uint8_t link_issue);
void jetkvm_screen_port_bar_render_styled(uint16_t *fb_rgb565, int fb_height,
                                          uint8_t style, int8_t hdmi_state,
                                          int8_t usb_state, int16_t sessions,
                                          uint8_t link_issue, uint8_t contrast_mode,
                                          uint32_t age_sec);
void jetkvm_screen_mac_face_render(uint16_t *fb_rgb565,
                                   const jetkvm_screen_mac_telemetry_t *t);
void jetkvm_screen_themed_face_render(uint16_t *fb_rgb565,
                                      const jetkvm_screen_mac_telemetry_t *t,
                                      bool show_port_bar);
void jetkvm_screen_meticulous_render(uint16_t *fb_rgb565,
                                     const jetkvm_screen_mac_telemetry_t *t,
                                     bool show_port_bar);
void jetkvm_screen_network_face_render(uint16_t *fb_rgb565,
                                       const jetkvm_screen_mac_telemetry_t *t,
                                       bool show_port_bar);

#ifdef __cplusplus
}
#endif
