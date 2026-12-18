#include "jetkvm_screen_face_draw.h"
#include "jetkvm_screen_deck.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef enum {
    THEME_KIND_HOST = 0,
    THEME_KIND_LAB = 1,
    THEME_KIND_NET = 2,
    THEME_KIND_PRINT = 3,
    THEME_KIND_BREW = 4,
} theme_kind_t;

typedef struct {
    char name[20];
    char value[32];
    char unit[8];
    jetkvm_fd_icon_t icon;
    float ratio;
    bool has_ratio;
    bool bad;
    uint32_t swatch;
    bool has_series;
    float series[32];
    int series_len;
} theme_metric_t;

typedef struct {
    theme_kind_t kind;
    jetkvm_fd_icon_t icon;
    char title[36];
    char state[32];
    bool warn;
    bool missing;
    uint32_t tick;
    uint8_t brew_state;
    uint16_t brew_weight;
    bool compact;
    theme_metric_t hero;
    theme_metric_t rows[4];
} theme_model_t;

static float clamp01(float v)
{
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

static uint32_t dark_safe_swatch(uint32_t swatch, uint32_t fallback)
{
    if (swatch == 0U) return fallback;
    uint32_t r = (swatch >> 16) & 0xffU;
    uint32_t g = (swatch >> 8) & 0xffU;
    uint32_t b = swatch & 0xffU;
    uint32_t luma = (r * 299U + g * 587U + b * 114U) / 1000U;
    if (luma < 110U) {
        r = r + ((255U - r) * 55U) / 100U;
        g = g + ((255U - g) * 55U) / 100U;
        b = b + ((255U - b) * 55U) / 100U;
        return (r << 16) | (g << 8) | b;
    }
    return swatch;
}

static const lv_font_t *pick_hero_font(const char *hbuf, const char *unit, int avail_w)
{
    int uw = (unit && unit[0] && strcmp(unit, "%") != 0)
                 ? (jetkvm_fd_measure_text(&ui_font_font_book16, unit, 0) + 8)
                 : 0;
    if (jetkvm_fd_measure_text(&ui_font_display_bold34, hbuf, -2) + uw <= avail_w) {
        return &ui_font_display_bold34;
    }
    if (jetkvm_fd_measure_text(&ui_font_font_bold30, hbuf, -2) + uw <= avail_w) {
        return &ui_font_font_bold30;
    }
    return &ui_font_font_book24;
}

static int trace_window_len(uint8_t range_mode)
{
    if (range_mode == JETKVM_DECK_TRACE_RANGE_15S) return 15;
    if (range_mode == JETKVM_DECK_TRACE_RANGE_30S) return 30;
    return 60;
}

static void downsample_u8(const uint8_t *src, int n, uint8_t range_mode,
                          float max_v, float *dst, int *len_out)
{
    if (n > (int)JETKVM_MAC_HIST_LEN) n = (int)JETKVM_MAC_HIST_LEN;
    if (n <= 1 || max_v <= 0.0f) {
        *len_out = 0;
        return;
    }
    int win = trace_window_len(range_mode);
    int start = n > win ? (n - win) : 0;
    int avail = n - start;
    int out_n = avail > 32 ? 32 : avail;
    for (int i = 0; i < out_n; ++i) {
        int idx = start + (i * (avail - 1)) / (out_n > 1 ? (out_n - 1) : 1);
        dst[i] = clamp01((float)src[idx] / max_v);
    }
    *len_out = out_n;
}

static void downsample_u16(const uint16_t *src, int n, uint8_t range_mode,
                           float max_v, float *dst, int *len_out)
{
    if (n > (int)JETKVM_MAC_HIST_LEN) n = (int)JETKVM_MAC_HIST_LEN;
    if (n <= 1 || max_v <= 0.0f) {
        *len_out = 0;
        return;
    }
    int win = trace_window_len(range_mode);
    int start = n > win ? (n - win) : 0;
    int avail = n - start;
    int out_n = avail > 32 ? 32 : avail;
    float peak = max_v;
    for (int i = start; i < n; ++i) {
        if ((float)src[i] > peak) peak = (float)src[i];
    }
    for (int i = 0; i < out_n; ++i) {
        int idx = start + (i * (avail - 1)) / (out_n > 1 ? (out_n - 1) : 1);
        dst[i] = clamp01((float)src[idx] / peak);
    }
    *len_out = out_n;
}

static const char *metic_state_short(uint8_t st, bool ready_confirmed, bool shot_confirmed)
{
    switch (st) {
    case JETKVM_METIC_STATE_OFFLINE: return "Offline";
    case JETKVM_METIC_STATE_IDLE: return "Idle";
    case JETKVM_METIC_STATE_HEATING: return "Heating";
    case JETKVM_METIC_STATE_READY: return ready_confirmed ? "Ready" : "Heating";
    case JETKVM_METIC_STATE_PREINFUSION: return "Preinfuse";
    case JETKVM_METIC_STATE_BREWING: return "Brewing";
    case JETKVM_METIC_STATE_FINISHING: return "Retract";
    case JETKVM_METIC_STATE_COMPLETE: return shot_confirmed ? "Done" : "Finishing";
    case JETKVM_METIC_STATE_PURGING: return "Purging";
    case JETKVM_METIC_STATE_ERROR: return "Error";
    default: return "Idle";
    }
}

static void build_theme_model(const jetkvm_screen_mac_telemetry_t *t, theme_model_t *m)
{
    memset(m, 0, sizeof(*m));
    m->missing = t->missing;
    m->tick = t->tick;
    m->compact = (t->view_opts & JETKVM_DECK_VIEW_OPT_COMPACT_BIT) != 0U;
    uint8_t pri = t->view_opts & JETKVM_DECK_VIEW_OPT_PRIMARY_MASK;

    if (t->layout == JETKVM_MAC_FACE_NONE) {
        const jetkvm_native_telemetry_t *nd = &t->native_dev;
        m->kind = nd->view_id == JETKVM_DECK_VIEW_NETWORK ? THEME_KIND_NET : THEME_KIND_HOST;
        m->icon = nd->view_id == JETKVM_DECK_VIEW_NETWORK ? JETKVM_FD_ICON_ROUTER : JETKVM_FD_ICON_CPU;
        (void)snprintf(m->title, sizeof(m->title), "%s",
                       jetkvm_deck_view_label(nd->view_id));
        m->warn = nd->link_warn || t->hdmi_state == 0 || t->usb_state == 0;
        (void)snprintf(m->state, sizeof(m->state), "%s",
                       nd->ap_active ? "AP Mode" : (nd->eth_up || nd->wifi_up ? "Online" : "No Net"));

        if (nd->view_id == JETKVM_DECK_VIEW_AI_OPS) {
            (void)snprintf(m->hero.name, sizeof(m->hero.name), "MCP Agents");
            (void)snprintf(m->hero.value, sizeof(m->hero.value), "%u", (unsigned)nd->ai_agents);
            (void)snprintf(m->hero.unit, sizeof(m->hero.unit), "act");
            m->hero.icon = JETKVM_FD_ICON_MCP;
            m->hero.ratio = clamp01((float)nd->ai_agents / 6.0f);
            m->hero.has_ratio = true;
        } else if (nd->view_id == JETKVM_DECK_VIEW_NETWORK) {
            (void)snprintf(m->hero.name, sizeof(m->hero.name), "Link");
            (void)snprintf(m->hero.value, sizeof(m->hero.value), "%s",
                           nd->eth_up ? "ETH" : (nd->wifi_up ? "WIFI" : "OFF"));
            m->hero.icon = JETKVM_FD_ICON_WIFI;
            m->hero.ratio = (nd->eth_up || nd->wifi_up) ? 1.0f : 0.0f;
            m->hero.has_ratio = true;
        } else {
            (void)snprintf(m->hero.name, sizeof(m->hero.name), "Viewers");
            if (t->sessions < 0) {
                (void)snprintf(m->hero.value, sizeof(m->hero.value), "?");
                m->hero.unit[0] = '\0';
                m->hero.ratio = 0.0f;
                m->hero.has_ratio = false;
            } else {
                (void)snprintf(m->hero.value, sizeof(m->hero.value), "%d", (int)t->sessions);
                (void)snprintf(m->hero.unit, sizeof(m->hero.unit), "live");
                m->hero.ratio = t->sessions > 0 ? 1.0f : 0.25f;
                m->hero.has_ratio = true;
            }
            m->hero.icon = JETKVM_FD_ICON_HDMI;
        }

        (void)snprintf(m->rows[0].name, sizeof(m->rows[0].name), "HDMI");
        (void)snprintf(m->rows[0].value, sizeof(m->rows[0].value), "%s",
                       t->hdmi_state > 0 ? (nd->res[0] ? nd->res : "Signal")
                                         : (t->hdmi_state == 0 ? "No Sig" : "?"));
        m->rows[0].icon = JETKVM_FD_ICON_HDMI;
        m->rows[0].bad = t->hdmi_state == 0;

        (void)snprintf(m->rows[1].name, sizeof(m->rows[1].name), "USB");
        (void)snprintf(m->rows[1].value, sizeof(m->rows[1].value), "%s",
                       t->usb_state > 0 ? "HID OK" : (t->usb_state == 0 ? "Unplug" : "?"));
        m->rows[1].icon = JETKVM_FD_ICON_USB;
        m->rows[1].bad = t->usb_state == 0;

        (void)snprintf(m->rows[2].name, sizeof(m->rows[2].name), "IP");
        (void)snprintf(m->rows[2].value, sizeof(m->rows[2].value), "%s",
                       nd->ip[0] ? nd->ip : "--");
        m->rows[2].icon = JETKVM_FD_ICON_NET;

        (void)snprintf(m->rows[3].name, sizeof(m->rows[3].name), "Cloud");
        (void)snprintf(m->rows[3].value, sizeof(m->rows[3].value), "%s",
                       nd->cloud_up ? "Linked" : "Local");
        m->rows[3].icon = JETKVM_FD_ICON_WIFI;
        return;
    }

    if (jetkvm_is_meticulous_face(t->layout)) {
        const jetkvm_meticulous_telemetry_t *b = &t->meticulous;
        m->kind = THEME_KIND_BREW;
        m->icon = JETKVM_FD_ICON_ESPRESSO;
        m->brew_state = b->state;
        m->brew_weight = b->weight_tenths;
        (void)snprintf(m->title, sizeof(m->title), "%s",
                       b->profile[0] ? b->profile : "Meticulous");
        (void)snprintf(m->state, sizeof(m->state), "%s",
                       metic_state_short(b->state, b->ready_confirmed, b->shot_confirmed));
        m->warn = (b->state == JETKVM_METIC_STATE_ERROR || b->state == JETKVM_METIC_STATE_OFFLINE);
        if (t->missing || b->state == JETKVM_METIC_STATE_OFFLINE) {
            (void)snprintf(m->hero.name, sizeof(m->hero.name), "Status");
            (void)snprintf(m->hero.value, sizeof(m->hero.value), "--");
            m->hero.icon = JETKVM_FD_ICON_OFFLINE;
            (void)snprintf(m->rows[0].name, sizeof(m->rows[0].name), "Temp");
            (void)snprintf(m->rows[0].value, sizeof(m->rows[0].value), "--");
            m->rows[0].icon = JETKVM_FD_ICON_CHAMBER;
            (void)snprintf(m->rows[1].name, sizeof(m->rows[1].name), "Press");
            (void)snprintf(m->rows[1].value, sizeof(m->rows[1].value), "--");
            m->rows[1].icon = JETKVM_FD_ICON_NOZZLE;
            (void)snprintf(m->rows[2].name, sizeof(m->rows[2].name), "Flow");
            (void)snprintf(m->rows[2].value, sizeof(m->rows[2].value), "--");
            m->rows[2].icon = JETKVM_FD_ICON_DOWN;
            (void)snprintf(m->rows[3].name, sizeof(m->rows[3].name), "Time");
            (void)snprintf(m->rows[3].value, sizeof(m->rows[3].value), "--");
            m->rows[3].icon = JETKVM_FD_ICON_CLOCK;
            return;
        }

        bool brewing = (b->state == JETKVM_METIC_STATE_PREINFUSION ||
                        b->state == JETKVM_METIC_STATE_BREWING ||
                        b->state == JETKVM_METIC_STATE_FINISHING ||
                        b->state == JETKVM_METIC_STATE_COMPLETE);
        if (brewing || pri == 1U) {
            (void)snprintf(m->hero.name, sizeof(m->hero.name), "Yield");
            (void)snprintf(m->hero.value, sizeof(m->hero.value), "%u.%u",
                           (unsigned)(b->weight_tenths / 10U), (unsigned)(b->weight_tenths % 10U));
            (void)snprintf(m->hero.unit, sizeof(m->hero.unit), "g");
            m->hero.icon = JETKVM_FD_ICON_ESPRESSO;
            float goal = b->target_yield_tenths > 0 ? (float)b->target_yield_tenths : 360.0f;
            m->hero.ratio = clamp01((float)b->weight_tenths / goal);
            m->hero.has_ratio = true;
            downsample_u16(b->hist_weight_tenths, b->hist_count, t->trace_range_mode,
                           goal, m->hero.series, &m->hero.series_len);
            m->hero.has_series = m->hero.series_len > 1;
        } else {
            (void)snprintf(m->hero.name, sizeof(m->hero.name), "Water");
            (void)snprintf(m->hero.value, sizeof(m->hero.value), "%u.%u",
                           (unsigned)(b->water_temp_tenths / 10U), (unsigned)(b->water_temp_tenths % 10U));
            (void)snprintf(m->hero.unit, sizeof(m->hero.unit), "C");
            m->hero.icon = JETKVM_FD_ICON_CHAMBER;
            float tgt = b->target_temp_tenths > 0 ? (float)b->target_temp_tenths : 930.0f;
            m->hero.ratio = clamp01((float)b->water_temp_tenths / tgt);
            m->hero.has_ratio = true;
        }

        (void)snprintf(m->rows[0].name, sizeof(m->rows[0].name), "Temp");
        (void)snprintf(m->rows[0].value, sizeof(m->rows[0].value), "%u.%uC",
                       (unsigned)(b->water_temp_tenths / 10U), (unsigned)(b->water_temp_tenths % 10U));
        m->rows[0].icon = JETKVM_FD_ICON_CHAMBER;
        m->rows[0].ratio = clamp01((float)b->water_temp_tenths / 1000.0f);
        m->rows[0].has_ratio = true;

        (void)snprintf(m->rows[1].name, sizeof(m->rows[1].name), "Press");
        (void)snprintf(m->rows[1].value, sizeof(m->rows[1].value), "%u.%u b",
                       (unsigned)(b->pressure_tenths / 10U), (unsigned)(b->pressure_tenths % 10U));
        m->rows[1].icon = JETKVM_FD_ICON_NOZZLE;
        m->rows[1].ratio = clamp01((float)b->pressure_tenths / 100.0f);
        m->rows[1].has_ratio = true;

        (void)snprintf(m->rows[2].name, sizeof(m->rows[2].name), "Flow");
        (void)snprintf(m->rows[2].value, sizeof(m->rows[2].value), "%u.%u ml",
                       (unsigned)(b->flow_tenths / 10U), (unsigned)(b->flow_tenths % 10U));
        m->rows[2].icon = JETKVM_FD_ICON_DOWN;
        m->rows[2].ratio = clamp01((float)b->flow_tenths / 60.0f);
        m->rows[2].has_ratio = true;

        (void)snprintf(m->rows[3].name, sizeof(m->rows[3].name), "Time");
        (void)snprintf(m->rows[3].value, sizeof(m->rows[3].value), "%u.%us",
                       (unsigned)(b->elapsed_tenths / 10U), (unsigned)(b->elapsed_tenths % 10U));
        m->rows[3].icon = JETKVM_FD_ICON_CLOCK;
        return;
    }

    if (jetkvm_is_network_face(t->layout)) {
        const jetkvm_network_telemetry_t *n = &t->net;
        m->kind = THEME_KIND_NET;
        m->icon = JETKVM_FD_ICON_ROUTER;
        (void)snprintf(m->title, sizeof(m->title), "%s",
                       n->gateway[0] ? n->gateway : "Home Net");
        (void)snprintf(m->state, sizeof(m->state), "%s",
                       !n->online ? "Offline" : (n->degraded ? "Degraded" : "Healthy"));
        m->warn = !n->online || n->degraded;
        if (t->missing || !n->online) {
            (void)snprintf(m->hero.name, sizeof(m->hero.name), "Status");
            (void)snprintf(m->hero.value, sizeof(m->hero.value), "--");
            m->hero.icon = JETKVM_FD_ICON_OFFLINE;
            (void)snprintf(m->rows[0].name, sizeof(m->rows[0].name), "Upload");
            (void)snprintf(m->rows[0].value, sizeof(m->rows[0].value), "--");
            m->rows[0].icon = JETKVM_FD_ICON_UP;
            (void)snprintf(m->rows[1].name, sizeof(m->rows[1].name), "Ping");
            (void)snprintf(m->rows[1].value, sizeof(m->rows[1].value), "--");
            m->rows[1].icon = JETKVM_FD_ICON_CLOCK;
            (void)snprintf(m->rows[2].name, sizeof(m->rows[2].name), "Bands");
            (void)snprintf(m->rows[2].value, sizeof(m->rows[2].value), "--");
            m->rows[2].icon = JETKVM_FD_ICON_WIFI;
            (void)snprintf(m->rows[3].name, sizeof(m->rows[3].name), "APs");
            (void)snprintf(m->rows[3].value, sizeof(m->rows[3].value), "--");
            m->rows[3].icon = JETKVM_FD_ICON_ROUTER;
            return;
        }

        if (t->layout == JETKVM_NET_FACE_BANDS || pri == 1U) {
            (void)snprintf(m->hero.name, sizeof(m->hero.name), "Clients");
            (void)snprintf(m->hero.value, sizeof(m->hero.value), "%u", (unsigned)n->clients_total);
            (void)snprintf(m->hero.unit, sizeof(m->hero.unit), "dev");
            m->hero.icon = JETKVM_FD_ICON_WIFI;
            m->hero.ratio = clamp01((float)n->clients_total / 80.0f);
            m->hero.has_ratio = true;
        } else {
            (void)snprintf(m->hero.name, sizeof(m->hero.name), "Downlink");
            (void)snprintf(m->hero.value, sizeof(m->hero.value), "%u.%u",
                           (unsigned)(n->down_mbps_tenths / 10U), (unsigned)(n->down_mbps_tenths % 10U));
            (void)snprintf(m->hero.unit, sizeof(m->hero.unit), "Mb/s");
            m->hero.icon = JETKVM_FD_ICON_DOWN;
            m->hero.ratio = clamp01((float)n->down_mbps_tenths / 10000.0f);
            m->hero.has_ratio = true;
            downsample_u16(n->hist_down_tenths, n->hist_count, t->trace_range_mode,
                           500.0f, m->hero.series, &m->hero.series_len);
            m->hero.has_series = m->hero.series_len > 1;
        }

        (void)snprintf(m->rows[0].name, sizeof(m->rows[0].name), "Upload");
        (void)snprintf(m->rows[0].value, sizeof(m->rows[0].value), "%u.%u Mb",
                       (unsigned)(n->up_mbps_tenths / 10U), (unsigned)(n->up_mbps_tenths % 10U));
        m->rows[0].icon = JETKVM_FD_ICON_UP;
        m->rows[0].ratio = clamp01((float)n->up_mbps_tenths / 5000.0f);
        m->rows[0].has_ratio = true;

        (void)snprintf(m->rows[1].name, sizeof(m->rows[1].name), "Ping");
        (void)snprintf(m->rows[1].value, sizeof(m->rows[1].value), "%u.%u ms",
                       (unsigned)(n->latency_tenths / 10U), (unsigned)(n->latency_tenths % 10U));
        m->rows[1].icon = JETKVM_FD_ICON_CLOCK;
        m->rows[1].bad = n->latency_tenths > 600U;

        (void)snprintf(m->rows[2].name, sizeof(m->rows[2].name), "Bands");
        (void)snprintf(m->rows[2].value, sizeof(m->rows[2].value), "%u/%u/%u",
                       (unsigned)n->clients_2g, (unsigned)n->clients_5g, (unsigned)n->clients_6g);
        m->rows[2].icon = JETKVM_FD_ICON_WIFI;

        (void)snprintf(m->rows[3].name, sizeof(m->rows[3].name), "APs");
        (void)snprintf(m->rows[3].value, sizeof(m->rows[3].value), "%u/%u",
                       (unsigned)n->aps_online, (unsigned)n->aps_total);
        m->rows[3].icon = JETKVM_FD_ICON_ROUTER;
        m->rows[3].bad = n->aps_online < n->aps_total;
        return;
    }

    if (jetkvm_is_bambu_face(t->layout)) {
        const jetkvm_bambu_telemetry_t *b = &t->bambu;
        m->kind = THEME_KIND_PRINT;
        m->icon = JETKVM_FD_ICON_PRINT;
        (void)snprintf(m->title, sizeof(m->title), "%s", b->job[0] ? b->job : "Bambu X2D");
        (void)snprintf(m->state, sizeof(m->state), "%s",
                       b->held ? "Paused" : (b->done ? "Complete" : (b->idle ? "Idle" : "Printing")));
        m->warn = b->held;

        if (pri == 1U || t->layout == JETKVM_BAMBU_FACE_THERMALS) {
            (void)snprintf(m->hero.name, sizeof(m->hero.name), "Nozzle");
            (void)snprintf(m->hero.value, sizeof(m->hero.value), "%u", (unsigned)b->nozzle_c);
            (void)snprintf(m->hero.unit, sizeof(m->hero.unit), "C");
            m->hero.icon = JETKVM_FD_ICON_NOZZLE;
            m->hero.ratio = clamp01((float)b->nozzle_c / 300.0f);
            m->hero.has_ratio = true;
        } else {
            (void)snprintf(m->hero.name, sizeof(m->hero.name), "Progress");
            (void)snprintf(m->hero.value, sizeof(m->hero.value), "%u", (unsigned)b->pct);
            (void)snprintf(m->hero.unit, sizeof(m->hero.unit), "%%");
            m->hero.icon = JETKVM_FD_ICON_PRINT;
            m->hero.ratio = clamp01((float)b->pct / 100.0f);
            m->hero.has_ratio = true;
        }

        (void)snprintf(m->rows[0].name, sizeof(m->rows[0].name), "Nozzle");
        (void)snprintf(m->rows[0].value, sizeof(m->rows[0].value), "%uC", (unsigned)b->nozzle_c);
        m->rows[0].icon = JETKVM_FD_ICON_NOZZLE;
        m->rows[0].ratio = clamp01((float)b->nozzle_c / 300.0f);
        m->rows[0].has_ratio = true;

        (void)snprintf(m->rows[1].name, sizeof(m->rows[1].name), "Bed");
        (void)snprintf(m->rows[1].value, sizeof(m->rows[1].value), "%uC", (unsigned)b->bed_c);
        m->rows[1].icon = JETKVM_FD_ICON_BED;
        m->rows[1].ratio = clamp01((float)b->bed_c / 110.0f);
        m->rows[1].has_ratio = true;

        (void)snprintf(m->rows[2].name, sizeof(m->rows[2].name), "Layer");
        (void)snprintf(m->rows[2].value, sizeof(m->rows[2].value), "%u/%u",
                       (unsigned)b->layer, (unsigned)b->total_layers);
        m->rows[2].icon = JETKVM_FD_ICON_LAYER;

        (void)snprintf(m->rows[3].name, sizeof(m->rows[3].name), "ETA");
        (void)snprintf(m->rows[3].value, sizeof(m->rows[3].value), "%s",
                       b->eta[0] ? b->eta : (b->time_str[0] ? b->time_str : "--"));
        m->rows[3].icon = JETKVM_FD_ICON_CLOCK;
        if (b->active_spool >= 0 && b->active_spool < 4 && !b->spools[b->active_spool].empty) {
            m->rows[3].swatch = b->spools[b->active_spool].color_hex;
        }
        return;
    }

    if (jetkvm_is_unraid_face(t->layout)) {
        const jetkvm_unraid_telemetry_t *u = &t->unraid;
        m->kind = THEME_KIND_LAB;
        m->icon = JETKVM_FD_ICON_TOWER;
        (void)snprintf(m->title, sizeof(m->title), "%s", u->host[0] ? u->host : "Unraid");
        (void)snprintf(m->state, sizeof(m->state), "%s",
                       u->problem ? (u->problem_label[0] ? u->problem_label : "Warn") : "Healthy");
        m->warn = u->problem;

        if (pri == 1U || t->layout == JETKVM_UNRAID_FACE_LOAD_RINGS) {
            (void)snprintf(m->hero.name, sizeof(m->hero.name), "CPU Load");
            (void)snprintf(m->hero.value, sizeof(m->hero.value), "%u", (unsigned)u->cpu);
            (void)snprintf(m->hero.unit, sizeof(m->hero.unit), "%%");
            m->hero.icon = JETKVM_FD_ICON_CPU;
            m->hero.ratio = clamp01((float)u->cpu / 100.0f);
            m->hero.has_ratio = true;
            downsample_u8(u->hist_cpu, u->hist_count, t->trace_range_mode,
                          100.0f, m->hero.series, &m->hero.series_len);
            m->hero.has_series = m->hero.series_len > 1;
        } else {
            (void)snprintf(m->hero.name, sizeof(m->hero.name), "Array");
            (void)snprintf(m->hero.value, sizeof(m->hero.value), "%u", (unsigned)u->capacity);
            (void)snprintf(m->hero.unit, sizeof(m->hero.unit), "%%");
            m->hero.icon = JETKVM_FD_ICON_ARRAY;
            m->hero.ratio = clamp01((float)u->capacity / 100.0f);
            m->hero.has_ratio = true;
        }

        (void)snprintf(m->rows[0].name, sizeof(m->rows[0].name), "Docker");
        (void)snprintf(m->rows[0].value, sizeof(m->rows[0].value), "%u/%u",
                       (unsigned)u->running, (unsigned)u->total_containers);
        m->rows[0].icon = JETKVM_FD_ICON_DOCKER;
        m->rows[0].ratio = u->total_containers > 0
                               ? clamp01((float)u->running / (float)u->total_containers)
                               : 0.0f;
        m->rows[0].has_ratio = u->total_containers > 0;

        (void)snprintf(m->rows[1].name, sizeof(m->rows[1].name), "CPU");
        (void)snprintf(m->rows[1].value, sizeof(m->rows[1].value), "%u%%", (unsigned)u->cpu);
        m->rows[1].icon = JETKVM_FD_ICON_CPU;
        m->rows[1].ratio = clamp01((float)u->cpu / 100.0f);
        m->rows[1].has_ratio = true;

        (void)snprintf(m->rows[2].name, sizeof(m->rows[2].name), "RAM");
        (void)snprintf(m->rows[2].value, sizeof(m->rows[2].value), "%u%%", (unsigned)u->ram);
        m->rows[2].icon = JETKVM_FD_ICON_RAM;
        m->rows[2].ratio = clamp01((float)u->ram / 100.0f);
        m->rows[2].has_ratio = true;

        (void)snprintf(m->rows[3].name, sizeof(m->rows[3].name), "Net");
        (void)snprintf(m->rows[3].value, sizeof(m->rows[3].value), "%u.%u Mb",
                       (unsigned)(u->down_mbps_tenths / 10U), (unsigned)(u->down_mbps_tenths % 10U));
        m->rows[3].icon = JETKVM_FD_ICON_NET;
        return;
    }

    m->kind = THEME_KIND_HOST;
    m->icon = JETKVM_FD_ICON_CPU;
    (void)snprintf(m->title, sizeof(m->title), "Mac mini");
    (void)snprintf(m->state, sizeof(m->state), "%s",
                   t->agents > 0 ? "MCP Active" : "Online");
    m->warn = t->cpu >= 90U || t->ram >= 92U;

    if (pri == 1U || t->layout == JETKVM_MAC_FACE_AGENT_WATCH) {
        (void)snprintf(m->hero.name, sizeof(m->hero.name), "MCP");
        (void)snprintf(m->hero.value, sizeof(m->hero.value), "%u", (unsigned)t->agents);
        (void)snprintf(m->hero.unit, sizeof(m->hero.unit), "act");
        m->hero.icon = JETKVM_FD_ICON_MCP;
        m->hero.ratio = clamp01((float)t->agents / 6.0f);
        m->hero.has_ratio = true;
    } else if (pri == 2U || t->layout == JETKVM_MAC_FACE_TRAFFIC) {
        (void)snprintf(m->hero.name, sizeof(m->hero.name), "Net Down");
        (void)snprintf(m->hero.value, sizeof(m->hero.value), "%u.%u",
                       (unsigned)(t->down_tenths / 10U), (unsigned)(t->down_tenths % 10U));
        (void)snprintf(m->hero.unit, sizeof(m->hero.unit), "MB/s");
        m->hero.icon = JETKVM_FD_ICON_DOWN;
        m->hero.ratio = clamp01((float)t->down_tenths / 500.0f);
        m->hero.has_ratio = true;
        downsample_u16(t->hist_down_tenths, t->hist_count, t->trace_range_mode,
                       50.0f, m->hero.series, &m->hero.series_len);
        m->hero.has_series = m->hero.series_len > 1;
    } else {
        (void)snprintf(m->hero.name, sizeof(m->hero.name), "CPU");
        (void)snprintf(m->hero.value, sizeof(m->hero.value), "%u", (unsigned)t->cpu);
        (void)snprintf(m->hero.unit, sizeof(m->hero.unit), "%%");
        m->hero.icon = JETKVM_FD_ICON_CPU;
        m->hero.ratio = clamp01((float)t->cpu / 100.0f);
        m->hero.has_ratio = true;
        downsample_u8(t->hist_cpu, t->hist_count, t->trace_range_mode,
                      100.0f, m->hero.series, &m->hero.series_len);
        m->hero.has_series = m->hero.series_len > 1;
    }

    (void)snprintf(m->rows[0].name, sizeof(m->rows[0].name), "RAM");
    (void)snprintf(m->rows[0].value, sizeof(m->rows[0].value), "%u%%", (unsigned)t->ram);
    m->rows[0].icon = JETKVM_FD_ICON_RAM;
    m->rows[0].ratio = clamp01((float)t->ram / 100.0f);
    m->rows[0].has_ratio = true;

    (void)snprintf(m->rows[1].name, sizeof(m->rows[1].name), "Down");
    (void)snprintf(m->rows[1].value, sizeof(m->rows[1].value), "%u.%u MB",
                   (unsigned)(t->down_tenths / 10U), (unsigned)(t->down_tenths % 10U));
    m->rows[1].icon = JETKVM_FD_ICON_DOWN;

    (void)snprintf(m->rows[2].name, sizeof(m->rows[2].name), "Up");
    (void)snprintf(m->rows[2].value, sizeof(m->rows[2].value), "%u.%u MB",
                   (unsigned)(t->up_tenths / 10U), (unsigned)(t->up_tenths % 10U));
    m->rows[2].icon = JETKVM_FD_ICON_UP;

    (void)snprintf(m->rows[3].name, sizeof(m->rows[3].name), "MCP");
    (void)snprintf(m->rows[3].value, sizeof(m->rows[3].value), "%u (%u)",
                   (unsigned)t->agents, (unsigned)t->calls);
    m->rows[3].icon = JETKVM_FD_ICON_MCP;
}

static void render_theme_missing(uint16_t *fb, uint32_t bg, uint32_t fg, uint32_t accent,
                                 const theme_model_t *m, int oy, int h)
{
    jetkvm_fd_clear(fb, bg);
    jetkvm_fd_icon(fb, JETKVM_FD_ICON_OFFLINE, 102.0f, (float)(oy + h / 2 - 42), 36.0f, accent, 2.4f);
    jetkvm_fd_text(fb, &ui_font_font_bold20, 120, oy + h / 2 + 16, m->title, fg, 1, 0);
    jetkvm_fd_text(fb, &ui_font_font_book16, 120, oy + h / 2 + 40, "Awaiting telemetry", accent, 1, 0);
}

static void render_swiftui(uint16_t *fb, const theme_model_t *m, int ox, int oy, int w, int h)
{
    const uint32_t bg = 0x030407U, white = 0xffffffU, muted = 0xc0c3cfU;
    const uint32_t green = 0xa6fb40U, pink = 0xff536eU, blue = 0x5ad6ffU, orange = 0xffc253U;
    uint32_t accent = m->warn ? orange :
                      m->kind == THEME_KIND_BREW ? 0x7ce6c4U :
                      m->kind == THEME_KIND_LAB ? green :
                      m->kind == THEME_KIND_NET ? 0x54f3ceU :
                      m->kind == THEME_KIND_PRINT ? 0xff7795U : blue;
    if (m->missing) {
        render_theme_missing(fb, bg, white, accent, m, oy, h);
        return;
    }
    jetkvm_fd_clear(fb, bg);

    char fit[24];
    jetkvm_fd_icon(fb, m->icon, (float)(ox + 1), (float)(oy + 2), 18.0f, accent, 2.2f);
    jetkvm_fd_fit_text(&ui_font_font_book16, m->title, 0, w - 92, fit, sizeof(fit));
    jetkvm_fd_text(fb, &ui_font_font_book16, ox + 24, oy + 17, fit, white, 0, 0);
    jetkvm_fd_text(fb, &ui_font_font_book16, ox + w - 2, oy + 17, m->state, accent, 2, 0);

    int split_y = oy + (h >= 210 ? 114 : 98);
    float rad = h >= 210 ? 34.0f : 29.0f;
    float cx = (float)ox + rad + 7.0f;
    float cy = (float)(oy + 23 + split_y) * 0.5f;
    jetkvm_fd_arc(fb, cx, cy, rad, h >= 210 ? 9.0f : 7.5f, -90.0f, 360.0f, 0x292932U);
    jetkvm_fd_arc(fb, cx, cy, rad, h >= 210 ? 9.0f : 7.5f, -90.0f, 360.0f * m->hero.ratio, accent);
    jetkvm_fd_icon(fb, m->hero.icon, cx - 12.0f, cy - 12.0f, 24.0f, accent, 2.3f);

    int sx = (int)(cx + rad + 12.0f);
    int sw = ox + w - sx - 2;
    jetkvm_fd_text(fb, &ui_font_font_book16, sx, oy + (h >= 210 ? 44 : 38), m->hero.name, muted, 0, 0);
    char hbuf[44];
    if (strcmp(m->hero.unit, "%") == 0) {
        (void)snprintf(hbuf, sizeof(hbuf), "%s%%", m->hero.value);
    } else {
        (void)snprintf(hbuf, sizeof(hbuf), "%s", m->hero.value);
    }
    int by = oy + (h >= 210 ? 82 : 73);
    const lv_font_t *hf = pick_hero_font(hbuf, m->hero.unit, sw);
    jetkvm_fd_text(fb, hf, sx, by, hbuf, white, 0, -2);
    if (m->hero.unit[0] && strcmp(m->hero.unit, "%") != 0) {
        jetkvm_fd_text(fb, &ui_font_font_book16, ox + w - 2, by - 2, m->hero.unit, accent, 2, 0);
    }
    if (m->hero.has_series) {
        jetkvm_fd_trace(fb, m->hero.series, m->hero.series_len,
                        (float)sx, (float)(split_y - 20), (float)sw, 15.0f, 1.0f,
                        accent, 2.0f, true, false, true);
    } else {
        jetkvm_fd_meter(fb, (float)sx, (float)(split_y - 14), (float)sw, 7.0f,
                        (int)(m->hero.ratio * 100.0f), accent, 0x2b303bU, 14, 2.0f);
    }

    int row_h = (oy + h - split_y) / 2;
    const uint32_t rcols[4] = {pink, blue, green, 0xcc99ffU};
    int count = m->compact ? 2 : 4;
    for (int i = 0; i < count; ++i) {
        const theme_metric_t *r = &m->rows[i];
        int rx = ox + (i % 2) * (w / 2 + 3);
        int ry = split_y + (i / 2) * row_h;
        int rw = w / 2 - 6;
        uint32_t rc = r->bad ? orange : dark_safe_swatch(r->swatch, rcols[i]);
        jetkvm_fd_fill_rrect(fb, (float)rx, (float)ry, (float)rw, 1.0f, 0.0f, 0x36363dU, 1.0f);
        if (r->swatch) {
            jetkvm_fd_dot(fb, (float)(rx + 7), (float)(ry + 13), 5.2f, white);
            jetkvm_fd_dot(fb, (float)(rx + 7), (float)(ry + 13), 3.8f, r->swatch);
        } else {
            jetkvm_fd_icon(fb, r->icon, (float)rx, (float)(ry + 6), 14.0f, rc, 2.0f);
        }
        jetkvm_fd_text(fb, &ui_font_font_book16, rx + 18, ry + 19, r->name, rc, 0, -1);
        const lv_font_t *vf = jetkvm_fd_measure_text(&ui_font_font_bold20, r->value, -1) > rw
                                  ? &ui_font_font_book16
                                  : &ui_font_font_bold20;
        jetkvm_fd_fit_text(vf, r->value, -1, rw, fit, sizeof(fit));
        jetkvm_fd_text(fb, vf, rx, ry + row_h - 6, fit, white, 0, -1);
    }
}

static void render_material(uint16_t *fb, const theme_model_t *m, int ox, int oy, int w, int h)
{
    const uint32_t bg = 0xfaf4e6U, ink = 0x272120U, purple = 0x4e3584U;
    const uint32_t fill = m->warn ? 0x822818U : purple;
    const uint32_t hot = m->warn ? 0xffdd8dU : 0xd7ed9dU;
    if (m->missing) {
        render_theme_missing(fb, bg, ink, fill, m, oy, h);
        return;
    }
    jetkvm_fd_clear(fb, bg);

    char fit[24];
    jetkvm_fd_icon(fb, m->icon, (float)(ox + 1), (float)(oy + 2), 18.0f, ink, 2.3f);
    jetkvm_fd_fit_text(&ui_font_font_book16, m->title, 0, w - 92, fit, sizeof(fit));
    jetkvm_fd_text(fb, &ui_font_font_book16, ox + 24, oy + 17, fit, ink, 0, 0);
    jetkvm_fd_text(fb, &ui_font_font_book16, ox + w - 2, oy + 17, m->state,
                   m->warn ? 0xa5230fU : purple, 2, 0);

    int hh = h >= 210 ? 84 : 72;
    jetkvm_fd_fill_rrect(fb, (float)ox, (float)(oy + 24), (float)w, (float)hh, 20.0f, fill, 1.0f);
    jetkvm_fd_text(fb, &ui_font_font_book16, ox + 14, oy + 44, m->hero.name, 0xffffffU, 0, 0);

    char hbuf[44];
    if (strcmp(m->hero.unit, "%") == 0) {
        (void)snprintf(hbuf, sizeof(hbuf), "%s%%", m->hero.value);
    } else {
        (void)snprintf(hbuf, sizeof(hbuf), "%s", m->hero.value);
    }
    const lv_font_t *hf = pick_hero_font(hbuf, m->hero.unit, w - 88);
    jetkvm_fd_text(fb, hf, ox + 13, oy + hh + 6, hbuf, 0xffffffU, 0, -2);
    if (m->hero.unit[0] && strcmp(m->hero.unit, "%") != 0) {
        int vw = jetkvm_fd_measure_text(hf, hbuf, -2);
        jetkvm_fd_text(fb, &ui_font_font_book16, ox + 17 + vw, oy + hh + 4, m->hero.unit, hot, 0, 0);
    }

    float bx = (float)(ox + w - 38);
    float by = (float)(oy + 24 + hh / 2);
    float br = h >= 210 ? 27.0f : 23.0f;
    jetkvm_fd_dot(fb, bx, by, br, hot);
    for (int p = 0; p < 11; ++p) {
        float ang = (float)p * (float)(2.0 * M_PI / 11.0);
        jetkvm_fd_dot(fb, bx + cosf(ang) * (br - 3.0f), by + sinf(ang) * (br - 3.0f), 6.5f, hot);
    }
    jetkvm_fd_icon(fb, m->hero.icon, bx - 12.0f, by - 12.0f, 24.0f, ink, 2.4f);

    jetkvm_fd_fill_rrect(fb, (float)(ox + 14), (float)(oy + 24 + hh - 8), (float)(w - 92), 4.0f, 2.0f, 0xffffffU, 0.32f);
    jetkvm_fd_fill_rrect(fb, (float)(ox + 14), (float)(oy + 24 + hh - 8), (float)(w - 92) * m->hero.ratio, 4.0f, 2.0f, hot, 1.0f);

    int top = oy + 24 + hh + 6;
    int gap = 4;
    int rh = (oy + h - top - gap) / 2;
    int rw = (w - gap) / 2;
    const uint32_t tiles[4] = {0xe7d9ffU, 0xffd5c5U, 0xd7ed9dU, 0xc6ece4U};
    const float rads[4] = {18.0f, 9.0f, 9.0f, 15.0f};
    int count = m->compact ? 2 : 4;
    for (int i = 0; i < count; ++i) {
        const theme_metric_t *r = &m->rows[i];
        int rx = ox + (i % 2) * (rw + gap);
        int ry = top + (i / 2) * (rh + gap);
        uint32_t tc = r->bad ? 0xffba9dU : tiles[i];
        jetkvm_fd_fill_rrect(fb, (float)rx, (float)ry, (float)rw, (float)rh, rads[i], tc, 1.0f);
        if (r->swatch) {
            jetkvm_fd_dot(fb, (float)(rx + 14), (float)(ry + 13), 5.0f, ink);
            jetkvm_fd_dot(fb, (float)(rx + 14), (float)(ry + 13), 3.8f, r->swatch);
        } else {
            jetkvm_fd_icon(fb, r->icon, (float)(rx + 8), (float)(ry + 6), 14.0f, ink, 2.3f);
        }
        jetkvm_fd_text(fb, &ui_font_font_book16, rx + 26, ry + 18, r->name, ink, 0, -1);
        const lv_font_t *vf = jetkvm_fd_measure_text(&ui_font_font_bold20, r->value, -1) > rw - 16
                                  ? &ui_font_font_book16
                                  : &ui_font_font_bold20;
        jetkvm_fd_fit_text(vf, r->value, -1, rw - 16, fit, sizeof(fit));
        jetkvm_fd_text(fb, vf, rx + 10, ry + rh - 6, fit, ink, 0, -1);
    }
}

static void render_cyberpunk(uint16_t *fb, const theme_model_t *m, int ox, int oy, int w, int h)
{
    const uint32_t bg = 0x0c0b17U, gold = 0xfaff12U, teal = 0x55fff3U;
    const uint32_t red = 0xff607bU, white = 0xf6f6ffU;
    uint32_t hc = m->warn ? red : gold;
    if (m->missing) {
        render_theme_missing(fb, bg, white, teal, m, oy, h);
        return;
    }
    jetkvm_fd_clear(fb, bg);
    jetkvm_fd_grid(fb, ox, oy + 24, w, h - 24, 18, 0x262140U, 0.45f, true);

    jetkvm_fd_fill_rrect(fb, (float)ox, (float)oy, 120.0f, 22.0f, 0.0f, gold, 1.0f);
    jetkvm_fd_triangle(fb, (float)(ox + 120), (float)oy, (float)(ox + 128), (float)oy,
                       (float)(ox + 120), (float)(oy + 22), bg);
    jetkvm_fd_icon(fb, m->icon, (float)(ox + 4), (float)(oy + 3), 15.0f, bg, 2.5f);
    char fit[24];
    jetkvm_fd_fit_text(&ui_font_font_book16, m->title, -1, 90, fit, sizeof(fit));
    jetkvm_fd_text(fb, &ui_font_font_book16, ox + 22, oy + 17, fit, bg, 0, -1);
    jetkvm_fd_text(fb, &ui_font_font_book16, ox + w - 2, oy + 17, m->state,
                   m->warn ? red : teal, 2, -1);

    int split_y = oy + (h >= 210 ? 98 : 85);
    char hbuf[44];
    if (strcmp(m->hero.unit, "%") == 0) {
        (void)snprintf(hbuf, sizeof(hbuf), "%s%%", m->hero.value);
    } else {
        (void)snprintf(hbuf, sizeof(hbuf), "%s", m->hero.value);
    }
    const lv_font_t *hf = pick_hero_font(hbuf, m->hero.unit, 100);
    int hy = oy + (h >= 210 ? 68 : 60);
    jetkvm_fd_text(fb, hf, ox + 2, hy, hbuf, hc, 0, -2);
    if (m->hero.unit[0] && strcmp(m->hero.unit, "%") != 0) {
        int vw = jetkvm_fd_measure_text(hf, hbuf, -2);
        jetkvm_fd_text(fb, &ui_font_font_book16, ox + 5 + vw, hy - 2, m->hero.unit, teal, 0, -1);
    }
    jetkvm_fd_text(fb, &ui_font_font_book16, ox + w - 2, oy + 40, m->hero.name, white, 2, 0);

    int eq_x = ox + 106;
    int eq_w = ox + w - eq_x - 2;
    int eq_h = split_y - (oy + 48);
    if (m->hero.has_series && m->hero.series_len > 1) {
        int bars = 18;
        float bw = (float)eq_w / (float)bars;
        for (int i = 0; i < bars; ++i) {
            int si = (i * (m->hero.series_len - 1)) / (bars - 1);
            float bh = fmaxf(2.0f, m->hero.series[si] * (float)eq_h);
            jetkvm_fd_fill_rrect(fb, (float)eq_x + (float)i * bw, (float)(split_y - 4) - bh,
                                 bw - 1.5f, bh, 0.0f, i > 14 ? hc : teal, 1.0f);
        }
    } else {
        for (int i = 0; i < 12; ++i) {
            float dx = (float)(eq_x + 4) + (float)i * (float)(eq_w - 6) / 12.0f;
            uint32_t sc = ((float)i / 12.0f) < m->hero.ratio ? teal : 0x3e3456U;
            jetkvm_fd_line(fb, dx, (float)(oy + 48), dx - 4.0f, (float)(split_y - 5), 4.0f, sc, 1.0f);
        }
    }

    jetkvm_fd_meter(fb, (float)(ox + 2), (float)(split_y - 12), 92.0f, 7.0f,
                    (int)(m->hero.ratio * 100.0f), hc, 0x30264aU, 12, 2.0f);
    jetkvm_fd_line(fb, (float)ox, (float)(split_y + 1), (float)(ox + w), (float)(split_y + 1), 1.0f, 0x64597bU, 1.0f);

    const uint32_t rcols[4] = {teal, 0xff7fb2U, teal, 0xd3a4ffU};
    int dy = (oy + h - split_y - 2) / 4;
    int count = m->compact ? 2 : 4;
    for (int i = 0; i < count; ++i) {
        const theme_metric_t *r = &m->rows[i];
        int cy = split_y + 2 + dy * i + dy / 2;
        uint32_t rc = r->bad ? red : dark_safe_swatch(r->swatch, rcols[i]);
        if (r->swatch) {
            jetkvm_fd_dot(fb, (float)(ox + 8), (float)cy, 5.2f, white);
            jetkvm_fd_dot(fb, (float)(ox + 8), (float)cy, 3.8f, r->swatch);
        } else {
            jetkvm_fd_icon(fb, r->icon, (float)(ox + 1), (float)(cy - 7), 15.0f, rc, 2.2f);
        }
        jetkvm_fd_text(fb, &ui_font_font_book16, ox + 20, cy + 5, r->name, rc, 0, -1);
        if (r->has_ratio) {
            jetkvm_fd_meter(fb, (float)(ox + 88), (float)(cy - 3), 56.0f, 7.0f,
                            (int)(r->ratio * 100.0f), rc, 0x39334dU, 10, 1.5f);
        }
        jetkvm_fd_text(fb, &ui_font_font_book16, ox + w - 2, cy + 5, r->value,
                       r->bad ? red : white, 2, -1);
    }
}

static void render_vice_coast(uint16_t *fb, const theme_model_t *m, int ox, int oy, int w, int h)
{
    const uint32_t night = 0x150e2bU, foam = 0x71f7ecU, rose = 0xff9bd6U;
    const uint32_t sand = 0xfff6e7U, alarm = 0xffcb71U;
    if (m->missing) {
        render_theme_missing(fb, night, sand, foam, m, oy, h);
        return;
    }
    jetkvm_fd_clear(fb, night);

    uint32_t st_col = m->warn ? alarm : foam;
    char fit[24];
    jetkvm_fd_icon(fb, m->icon, (float)(ox + 2), (float)(oy + 2), 16.0f, foam, 2.2f);
    jetkvm_fd_fit_text(&ui_font_font_book16, m->title, 0, w - 92, fit, sizeof(fit));
    jetkvm_fd_text(fb, &ui_font_font_book16, ox + 23, oy + 16, fit, sand, 0, 0);
    jetkvm_fd_text(fb, &ui_font_font_book16, ox + w - 2, oy + 16, m->state, st_col, 2, 0);

    int sy = oy + 23;
    int sh = h >= 210 ? 84 : 74;
    int sky_h = (sh * 3) / 4;
    jetkvm_fd_vgrad(fb, ox + 2, sy, w - 4, sky_h / 2, 0x40267fU, 0xb24299U);
    jetkvm_fd_vgrad(fb, ox + 2, sy + sky_h / 2, w - 4, sky_h - sky_h / 2, 0xb24299U, 0xffb27eU);
    jetkvm_fd_vgrad(fb, ox + 2, sy + sky_h, w - 4, sh - sky_h, 0xaa4da5U, night);

    float sun_x = (float)(ox + w - 64);
    float sun_y = (float)(sy + sky_h - 18);
    jetkvm_fd_dot(fb, sun_x, sun_y, 24.0f, 0xffcd77U);
    jetkvm_fd_dot(fb, sun_x, sun_y - 3.0f, 18.0f, 0xfffac1U);
    for (int b = 0; b < 4; ++b) {
        float by = sun_y + 4.0f + (float)b * 4.8f;
        jetkvm_fd_fill_rrect(fb, sun_x - 26.0f, by, 52.0f, 1.8f + (float)b * 0.4f, 0.0f, 0xd8558fU, 0.85f);
    }

    static const int bld[7][3] = {
        {96, 20, 12}, {110, 26, 9}, {121, 17, 10}, {134, 24, 11},
        {150, 14, 9}, {166, 22, 12}, {184, 28, 14}
    };
    for (int i = 0; i < 7; ++i) {
        int bx = ox + bld[i][0];
        int bh = bld[i][1];
        int bw = bld[i][2];
        if (bx + bw > ox + w - 2) continue;
        int by = sy + sky_h - bh;
        jetkvm_fd_fill_rrect(fb, (float)bx, (float)by, (float)bw, (float)bh, 0.0f,
                             i % 2 ? 0x35174eU : 0x271340U, 1.0f);
        uint32_t wc = i % 3 ? 0xfc6baaU : 0x73dfdeU;
        jetkvm_fd_line(fb, (float)(bx + 1), (float)(by + 1), (float)(bx + bw - 1), (float)(by + 1), 1.0f, wc, 0.9f);
    }

    for (int i = 0; i < 6; ++i) {
        jetkvm_fd_fill_rrect(fb, sun_x - 10.0f + (float)(i * 3), (float)(sy + sky_h + 2 + i * 3),
                             (float)(20 - i * 2), 1.5f, 0.0f, i % 2 ? 0xff83afU : 0xffcf8dU, 0.8f);
    }

    float px = (float)(ox + w - 22);
    float py = (float)(sy + 18);
    jetkvm_fd_line(fb, px, py, px + 8.0f, (float)(sy + sh), 3.2f, night, 1.0f);
    for (int f = 0; f < 5; ++f) {
        float ang = (-165.0f + (float)f * 45.0f) * (float)M_PI / 180.0f;
        jetkvm_fd_line(fb, px, py, px + cosf(ang) * 20.0f, py + sinf(ang) * 14.0f, 2.5f, night, 1.0f);
    }

    char hbuf[44];
    (void)snprintf(hbuf, sizeof(hbuf), "%s%s", m->hero.value,
                   strcmp(m->hero.unit, "%") == 0 ? "%" : "");
    const lv_font_t *hf = pick_hero_font(hbuf, m->hero.unit, 118);
    int vw = jetkvm_fd_measure_text(hf, hbuf, -2);
    int uw = (m->hero.unit[0] && strcmp(m->hero.unit, "%") != 0)
                 ? (jetkvm_fd_measure_text(&ui_font_font_book16, m->hero.unit, 0) + 6)
                 : 0;
    int scrim_w = vw + uw + 18;
    if (scrim_w < 108) scrim_w = 108;
    if (scrim_w > w - 8) scrim_w = w - 8;
    jetkvm_fd_fill_rrect(fb, (float)(ox + 2), (float)sy, (float)scrim_w, (float)sh, 0.0f, night, 0.78f);

    jetkvm_fd_icon(fb, m->hero.icon, (float)(ox + 7), (float)(sy + 4), 14.0f, rose, 2.2f);
    jetkvm_fd_text(fb, &ui_font_font_book16, ox + 25, sy + 16, m->hero.name, rose, 0, 0);
    jetkvm_fd_text(fb, hf, ox + 7, sy + sh - 18, hbuf, 0xda327eU, 0, -2);
    jetkvm_fd_text(fb, hf, ox + 5, sy + sh - 20, hbuf, sand, 0, -2);
    if (m->hero.unit[0] && strcmp(m->hero.unit, "%") != 0) {
        jetkvm_fd_text(fb, &ui_font_font_book16, ox + 8 + vw, sy + sh - 21, m->hero.unit, foam, 0, 0);
    }
    jetkvm_fd_meter(fb, (float)(ox + 7), (float)(sy + sh - 10), 86.0f, 6.0f,
                    (int)(m->hero.ratio * 100.0f), m->warn ? alarm : foam, 0x473360U, 12, 1.5f);

    int start = sy + sh + 4;
    int rh = (oy + h - start) / 4;
    const uint32_t rcols[4] = {foam, rose, 0x96c3ffU, 0xddabffU};
    int count = m->compact ? 2 : 4;
    for (int i = 0; i < count; ++i) {
        const theme_metric_t *r = &m->rows[i];
        int ry = start + rh * i;
        int cy = ry + rh / 2;
        uint32_t rc = r->bad ? alarm : dark_safe_swatch(r->swatch, rcols[i]);
        if (i > 0) {
            jetkvm_fd_line(fb, (float)(ox + 3), (float)ry, (float)(ox + w - 3), (float)ry, 1.0f, 0x392750U, 1.0f);
        }
        if (r->swatch) {
            jetkvm_fd_dot(fb, (float)(ox + 10), (float)cy, 5.2f, sand);
            jetkvm_fd_dot(fb, (float)(ox + 10), (float)cy, 3.8f, r->swatch);
        } else {
            jetkvm_fd_icon(fb, r->icon, (float)(ox + 3), (float)(cy - 7), 15.0f, rc, 2.1f);
        }
        jetkvm_fd_text(fb, &ui_font_font_book16, ox + 23, cy + 5, r->name, 0xe9dcfaU, 0, -1);
        if (r->has_ratio) {
            jetkvm_fd_meter(fb, (float)(ox + 88), (float)(cy - 3), 50.0f, 6.0f,
                            (int)(r->ratio * 100.0f), rc, 0x473360U, 8, 1.5f);
        }
        jetkvm_fd_text(fb, &ui_font_font_book16, ox + w - 3, cy + 5, r->value,
                       r->bad ? alarm : sand, 2, -1);
    }
}

static void draw_blueprint_schematic(uint16_t *fb, theme_kind_t kind, float x, float y)
{
    const uint32_t white = 0xf6fcffU, cyan = 0x73ecffU, ice = 0xc1edffU, glass = 0x104b91U, sh = 0x04275eU;
    if (kind == THEME_KIND_LAB) {
        for (int s = 3; s >= 0; --s) {
            float dy = (float)(s * 12);
            jetkvm_fd_fill_rrect(fb, x + 8.0f, y + 12.0f + dy, 74.0f, 10.0f, 2.0f, glass, 1.0f);
            jetkvm_fd_stroke_rrect(fb, x + 8.0f, y + 12.0f + dy, 74.0f, 10.0f, 2.0f, 1.1f, white, 1.0f);
            jetkvm_fd_line(fb, x + 14.0f, y + 17.0f + dy, x + 44.0f, y + 17.0f + dy, 1.5f, cyan, 1.0f);
            jetkvm_fd_dot(fb, x + 74.0f, y + 17.0f + dy, 2.0f, cyan);
        }
    } else if (kind == THEME_KIND_NET) {
        jetkvm_fd_line(fb, x + 22.0f, y + 40.0f, x + 20.0f, y + 14.0f, 2.0f, white, 1.0f);
        jetkvm_fd_line(fb, x + 70.0f, y + 40.0f, x + 72.0f, y + 14.0f, 2.0f, white, 1.0f);
        jetkvm_fd_arc(fb, x + 46.0f, y + 32.0f, 18.0f, 2.0f, -140.0f, 100.0f, cyan);
        jetkvm_fd_arc(fb, x + 46.0f, y + 32.0f, 11.0f, 2.0f, -140.0f, 100.0f, cyan);
        jetkvm_fd_dot(fb, x + 46.0f, y + 32.0f, 2.5f, white);
        jetkvm_fd_fill_rrect(fb, x + 10.0f, y + 42.0f, 72.0f, 22.0f, 3.0f, glass, 1.0f);
        jetkvm_fd_stroke_rrect(fb, x + 10.0f, y + 42.0f, 72.0f, 22.0f, 3.0f, 1.3f, white, 1.0f);
        for (int i = 0; i < 6; ++i) {
            jetkvm_fd_dot(fb, x + 18.0f + (float)i * 7.0f, y + 53.0f, 1.8f, i < 4 ? cyan : ice);
        }
    } else if (kind == THEME_KIND_PRINT) {
        jetkvm_fd_fill_rrect(fb, x + 14.0f, y + 8.0f, 64.0f, 62.0f, 3.0f, glass, 1.0f);
        jetkvm_fd_stroke_rrect(fb, x + 14.0f, y + 8.0f, 64.0f, 62.0f, 3.0f, 1.3f, white, 1.0f);
        jetkvm_fd_fill_rrect(fb, x + 20.0f, y + 18.0f, 52.0f, 44.0f, 2.0f, sh, 1.0f);
        jetkvm_fd_line(fb, x + 20.0f, y + 34.0f, x + 72.0f, y + 34.0f, 1.5f, ice, 1.0f);
        jetkvm_fd_fill_rrect(fb, x + 38.0f, y + 28.0f, 14.0f, 12.0f, 1.0f, glass, 1.0f);
        jetkvm_fd_stroke_rrect(fb, x + 38.0f, y + 28.0f, 14.0f, 12.0f, 1.0f, 1.2f, cyan, 1.0f);
        jetkvm_fd_line(fb, x + 26.0f, y + 54.0f, x + 66.0f, y + 54.0f, 2.0f, cyan, 1.0f);
    } else if (kind == THEME_KIND_BREW) {
        jetkvm_fd_fill_rrect(fb, x + 36.0f, y + 6.0f, 44.0f, 56.0f, 2.0f, glass, 1.0f);
        jetkvm_fd_stroke_rrect(fb, x + 36.0f, y + 6.0f, 44.0f, 56.0f, 2.0f, 1.2f, white, 1.0f);
        jetkvm_fd_fill_rrect(fb, x + 16.0f, y + 8.0f, 28.0f, 18.0f, 2.0f, sh, 1.0f);
        jetkvm_fd_stroke_rrect(fb, x + 16.0f, y + 8.0f, 28.0f, 18.0f, 2.0f, 1.2f, white, 1.0f);
        jetkvm_fd_line(fb, x + 30.0f, y + 26.0f, x + 30.0f, y + 36.0f, 2.2f, cyan, 1.0f);
        jetkvm_fd_fill_rrect(fb, x + 18.0f, y + 36.0f, 24.0f, 14.0f, 3.0f, glass, 1.0f);
        jetkvm_fd_stroke_rrect(fb, x + 18.0f, y + 36.0f, 24.0f, 14.0f, 3.0f, 1.2f, white, 1.0f);
        jetkvm_fd_fill_rrect(fb, x + 14.0f, y + 62.0f, 68.0f, 9.0f, 2.0f, sh, 1.0f);
        jetkvm_fd_stroke_rrect(fb, x + 14.0f, y + 62.0f, 68.0f, 9.0f, 2.0f, 1.2f, white, 1.0f);
        jetkvm_fd_dot(fb, x + 65.0f, y + 22.0f, 7.0f, sh);
        jetkvm_fd_arc(fb, x + 65.0f, y + 22.0f, 7.0f, 1.4f, 0.0f, 360.0f, cyan);
        jetkvm_fd_fill_rrect(fb, x + 23.0f, y + 53.0f, 14.0f, 9.0f, 2.0f, ice, 1.0f);
    } else {
        jetkvm_fd_fill_rrect(fb, x + 10.0f, y + 22.0f, 72.0f, 34.0f, 8.0f, glass, 1.0f);
        jetkvm_fd_stroke_rrect(fb, x + 10.0f, y + 22.0f, 72.0f, 34.0f, 8.0f, 1.4f, white, 1.0f);
        jetkvm_fd_diamond(fb, x + 46.0f, y + 39.0f, 14.0f, 9.0f, 1.2f, cyan, false, 0);
        jetkvm_fd_line(fb, x + 18.0f, y + 48.0f, x + 36.0f, y + 48.0f, 1.5f, ice, 1.0f);
        jetkvm_fd_dot(fb, x + 70.0f, y + 48.0f, 2.0f, cyan);
    }
}

static void render_blueprint(uint16_t *fb, const theme_model_t *m, int ox, int oy, int w, int h)
{
    const uint32_t blue = 0x073574U, white = 0xf6fcffU, cyan = 0x73ecffU;
    const uint32_t ice = 0xc1edffU, fine = 0x5187bdU, alert = 0xffd362U;
    if (m->missing) {
        render_theme_missing(fb, blue, white, cyan, m, oy, h);
        return;
    }
    jetkvm_fd_clear(fb, blue);
    jetkvm_fd_grid(fb, ox, oy, w, h, 10, 0x124583U, 1.0f, false);
    jetkvm_fd_grid(fb, ox, oy, w, h, 50, 0x245796U, 1.0f, false);

    uint32_t c = m->warn ? alert : cyan;
    char fit[24];
    jetkvm_fd_icon(fb, m->icon, (float)(ox + 2), (float)(oy + 2), 16.0f, cyan, 2.0f);
    jetkvm_fd_fit_text(&ui_font_font_book16, m->title, 0, w - 92, fit, sizeof(fit));
    jetkvm_fd_text(fb, &ui_font_font_book16, ox + 22, oy + 16, fit, white, 0, 0);
    jetkvm_fd_text(fb, &ui_font_font_book16, ox + w - 2, oy + 16, m->state, c, 2, 0);
    jetkvm_fd_line(fb, (float)(ox + 2), (float)(oy + 22), (float)(ox + w - 2), (float)(oy + 22), 1.0f, ice, 0.9f);

    int step = h >= 210 ? 22 : 19;
    int split = oy + h - step * 4 - 2;
    draw_blueprint_schematic(fb, m->kind, (float)(ox + 2), (float)(oy + 24 + (split - (oy + 24) - 74) / 2));

    int rx = ox + 100;
    int rw = ox + w - rx - 3;
    jetkvm_fd_icon(fb, m->hero.icon, (float)rx, (float)(oy + 28), 14.0f, c, 2.0f);
    jetkvm_fd_text(fb, &ui_font_font_book16, rx + 18, oy + 40, m->hero.name, ice, 0, 0);
    char hbuf[44];
    (void)snprintf(hbuf, sizeof(hbuf), "%s%s", m->hero.value,
                   strcmp(m->hero.unit, "%") == 0 ? "%" : "");
    const lv_font_t *hf = pick_hero_font(hbuf, m->hero.unit, rw);
    jetkvm_fd_text(fb, hf, rx, oy + 76, hbuf, white, 0, -2);
    if (m->hero.unit[0] && strcmp(m->hero.unit, "%") != 0) {
        jetkvm_fd_text(fb, &ui_font_font_book16, ox + w - 3, oy + 74, m->hero.unit, c, 2, 0);
    }

    float my = (float)(split - 12);
    jetkvm_fd_line(fb, (float)rx, my, (float)(rx + rw), my, 1.0f, fine, 1.0f);
    for (int i = 0; i <= 10; ++i) {
        float tx = (float)rx + (float)i * (float)rw / 10.0f;
        jetkvm_fd_line(fb, tx, my, tx, my + (i % 5 == 0 ? 5.0f : 3.0f), 1.0f,
                       ((float)i / 10.0f) <= m->hero.ratio ? ice : fine, 1.0f);
    }
    jetkvm_fd_line(fb, (float)rx, my, (float)rx + (float)rw * m->hero.ratio, my, 2.2f, c, 1.0f);

    jetkvm_fd_line(fb, (float)(ox + 2), (float)split, (float)(ox + w - 2), (float)split, 1.0f, ice, 0.9f);
    int count = m->compact ? 2 : 4;
    for (int i = 0; i < count; ++i) {
        const theme_metric_t *r = &m->rows[i];
        int base_y = split + step * i + step - 4;
        uint32_t rc = r->bad ? alert : cyan;
        jetkvm_fd_icon(fb, r->icon, (float)(ox + 2), (float)(base_y - 12), 14.0f, rc, 2.0f);
        jetkvm_fd_text(fb, &ui_font_font_book16, ox + 20, base_y, r->name, r->bad ? alert : ice, 0, -1);
        if (r->has_ratio) {
            float lx = (float)(ox + 88);
            float lw = 50.0f;
            float ly = (float)(base_y - 5);
            float mk = lx + lw * r->ratio;
            jetkvm_fd_line(fb, lx, ly, lx + lw, ly, 1.0f, fine, 1.0f);
            jetkvm_fd_line(fb, lx, ly, mk, ly, 2.2f, rc, 1.0f);
            jetkvm_fd_line(fb, mk, ly - 3.5f, mk, ly + 3.5f, 1.4f, white, 1.0f);
        }
        jetkvm_fd_text(fb, &ui_font_font_book16, ox + w - 2, base_y, r->value,
                       r->bad ? alert : white, 2, -1);
    }
}

static void render_pixel_grove(uint16_t *fb, const theme_model_t *m, int ox, int oy, int w, int h)
{
    const uint32_t bg = 0x121629U, white = 0xfff7d6U, green = 0xb9fa80U;
    const uint32_t amber = 0xffcf68U, cyan = 0x75e4f2U, hot = 0xff8c84U, ink = 0x161639U;
    if (m->missing) {
        render_theme_missing(fb, bg, white, green, m, oy, h);
        return;
    }
    jetkvm_fd_clear(fb, bg);

    char fit[24];
    jetkvm_fd_icon(fb, m->icon, (float)(ox + 1), (float)(oy + 1), 17.0f, green, 2.2f);
    jetkvm_fd_fit_text(&ui_font_font_book16, m->title, 0, w - 92, fit, sizeof(fit));
    jetkvm_fd_text(fb, &ui_font_font_book16, ox + 22, oy + 16, fit, white, 0, 0);
    jetkvm_fd_text(fb, &ui_font_font_book16, ox + w - 2, oy + 16, m->state,
                   m->warn ? hot : green, 2, 0);

    int aw = 100;
    int ah = h >= 210 ? 72 : 62;
    int ax = ox;
    int ay = oy + 24;
    int base = ay + ah - 7;
    int phase = (int)(m->tick % 4U);

    jetkvm_fd_fill_rrect(fb, (float)ax, (float)ay, (float)aw, (float)ah, 0.0f, 0x645ca9U, 1.0f);
    jetkvm_fd_fill_rrect(fb, (float)ax, (float)(ay + 12), (float)aw, (float)(ah - 12), 0.0f, 0xa86cbaU, 1.0f);
    jetkvm_fd_fill_rrect(fb, (float)ax, (float)(ay + 24), (float)aw, (float)(ah - 24), 0.0f, 0xe883a4U, 1.0f);
    jetkvm_fd_fill_rrect(fb, (float)ax, (float)(ay + 35), (float)aw, (float)(ah - 35), 0.0f, 0xffb281U, 1.0f);
    jetkvm_fd_fill_rrect(fb, (float)(ax + aw - 26), (float)(ay + 6), 14.0f, 14.0f, 0.0f, 0xffe0abU, 1.0f);

    int cx_cloud = ax + (int)((m->tick * 5U) % 66U);
    jetkvm_fd_fill_rrect(fb, (float)cx_cloud, (float)(ay + 13), 24.0f, 4.0f, 0.0f, 0xffe0abU, 1.0f);
    jetkvm_fd_fill_rrect(fb, (float)(cx_cloud + 5), (float)(ay + 10), 12.0f, 4.0f, 0.0f, 0xffe0abU, 1.0f);

    jetkvm_fd_fill_rrect(fb, (float)ax, (float)(base - 3), (float)aw, 10.0f, 0.0f, 0x344074U, 1.0f);
    jetkvm_fd_fill_rrect(fb, (float)ax, (float)base, (float)aw, 3.0f, 0.0f, 0x95ea85U, 1.0f);
    jetkvm_fd_fill_rrect(fb, (float)ax, (float)(base + 3), (float)aw, 2.0f, 0.0f, 0x44998bU, 1.0f);

    int sx = ax + aw / 2;
    if (m->kind == THEME_KIND_BREW) {
        jetkvm_fd_fill_rrect(fb, (float)ax, (float)(base - 6), (float)aw, 12.0f, 0.0f, 0xb96662U, 1.0f);
        jetkvm_fd_fill_rrect(fb, (float)(sx - 16), (float)(base - 44), 30.0f, 42.0f, 0.0f, 0x121124U, 1.0f);
        jetkvm_fd_fill_rrect(fb, (float)(sx - 14), (float)(base - 42), 26.0f, 36.0f, 0.0f, 0x282840U, 1.0f);
        jetkvm_fd_fill_rrect(fb, (float)(sx - 12), (float)(base - 46), 12.0f, 14.0f, 0.0f, 0x454667U, 1.0f);
        jetkvm_fd_fill_rrect(fb, (float)(sx - 8), (float)(base - 32), 4.0f, 6.0f, 0.0f, 0xabb2ceU, 1.0f);
        jetkvm_fd_fill_rrect(fb, (float)(sx - 13), (float)(base - 26), 14.0f, 9.0f, 0.0f, 0x55558eU, 1.0f);
        jetkvm_fd_fill_rrect(fb, (float)(sx - 10), (float)(base - 12), 8.0f, 8.0f, 0.0f, white, 1.0f);
        uint32_t led = m->brew_state == JETKVM_METIC_STATE_HEATING ? amber :
                       m->brew_state == JETKVM_METIC_STATE_BREWING ? cyan : green;
        jetkvm_fd_fill_rrect(fb, (float)(sx + 4), (float)(base - 38), 6.0f, 6.0f, 0.0f, led, 1.0f);
        if (m->brew_state == JETKVM_METIC_STATE_BREWING && m->brew_weight > 0) {
            jetkvm_fd_fill_rrect(fb, (float)(sx - 7), (float)(base - 17), 2.0f, 6.0f, 0.0f, amber, 1.0f);
        }
    } else if (m->kind == THEME_KIND_LAB) {
        jetkvm_fd_fill_rrect(fb, (float)(sx - 18), (float)(base - 42), 36.0f, 42.0f, 0.0f, ink, 1.0f);
        for (int i = 0; i < 4; ++i) {
            int ry = base - 38 + i * 9;
            jetkvm_fd_fill_rrect(fb, (float)(sx - 15), (float)ry, 30.0f, 7.0f, 0.0f, i % 2 ? 0x7473a1U : 0xa1a0c8U, 1.0f);
            jetkvm_fd_fill_rrect(fb, (float)(sx + 7), (float)(ry + 2), 4.0f, 3.0f, 0.0f,
                                 (m->warn && i == 1) ? hot : (i == phase ? white : green), 1.0f);
        }
    } else if (m->kind == THEME_KIND_PRINT) {
        jetkvm_fd_fill_rrect(fb, (float)(sx - 20), (float)(base - 42), 40.0f, 42.0f, 0.0f, ink, 1.0f);
        jetkvm_fd_fill_rrect(fb, (float)(sx - 17), (float)(base - 38), 34.0f, 32.0f, 0.0f, 0x2d305bU, 1.0f);
        int ph = (int)(m->hero.ratio * 20.0f);
        jetkvm_fd_fill_rrect(fb, (float)(sx - 9), (float)(base - 8 - ph), 18.0f, (float)ph, 0.0f, green, 1.0f);
        jetkvm_fd_fill_rrect(fb, (float)(sx - 17), (float)(base - 14 - ph), 34.0f, 3.0f, 0.0f, 0x8985bbU, 1.0f);
        jetkvm_fd_fill_rrect(fb, (float)(sx - 6 + phase * 3), (float)(base - 17 - ph), 8.0f, 7.0f, 0.0f, white, 1.0f);
    } else if (m->kind == THEME_KIND_NET) {
        jetkvm_fd_fill_rrect(fb, (float)(sx - 20), (float)(base - 12), 40.0f, 12.0f, 0.0f, ink, 1.0f);
        jetkvm_fd_fill_rrect(fb, (float)(sx - 18), (float)(base - 9), 36.0f, 5.0f, 0.0f, 0xa4b9cfU, 1.0f);
        jetkvm_fd_fill_rrect(fb, (float)(sx - 17), (float)(base - 28), 3.0f, 18.0f, 0.0f, ink, 1.0f);
        jetkvm_fd_fill_rrect(fb, (float)(sx + 14), (float)(base - 28), 3.0f, 18.0f, 0.0f, ink, 1.0f);
        jetkvm_fd_arc(fb, (float)sx, (float)(base - 22), 11.0f, 2.5f, -140.0f, 100.0f, phase % 2 ? cyan : white);
        jetkvm_fd_arc(fb, (float)sx, (float)(base - 22), 6.0f, 2.5f, -140.0f, 100.0f, green);
    } else {
        jetkvm_fd_fill_rrect(fb, (float)(sx - 20), (float)(base - 36), 40.0f, 32.0f, 0.0f, ink, 1.0f);
        jetkvm_fd_fill_rrect(fb, (float)(sx - 17), (float)(base - 33), 34.0f, 26.0f, 0.0f, white, 1.0f);
        jetkvm_fd_fill_rrect(fb, (float)(sx - 13), (float)(base - 29), 26.0f, 16.0f, 0.0f, cyan, 1.0f);
        int eye_h = phase == 2 ? 2 : 5;
        jetkvm_fd_fill_rrect(fb, (float)(sx - 7), (float)(base - 24), 4.0f, (float)eye_h, 0.0f, ink, 1.0f);
        jetkvm_fd_fill_rrect(fb, (float)(sx + 3), (float)(base - 24), 4.0f, (float)eye_h, 0.0f, ink, 1.0f);
        jetkvm_fd_fill_rrect(fb, (float)(sx - 4), (float)(base - 17), 8.0f, 2.0f, 0.0f, ink, 1.0f);
        jetkvm_fd_fill_rrect(fb, (float)(sx - 14), (float)(base - 4), 28.0f, 4.0f, 0.0f, white, 1.0f);
    }

    int rx = ax + aw + 8;
    int rw = ox + w - rx - 2;
    jetkvm_fd_text(fb, &ui_font_font_book16, rx, ay + 15, m->hero.name, cyan, 0, -1);
    char hbuf[44];
    (void)snprintf(hbuf, sizeof(hbuf), "%s%s", m->hero.value,
                   strcmp(m->hero.unit, "%") == 0 ? "%" : "");
    const lv_font_t *hf = pick_hero_font(hbuf, m->hero.unit, rw);
    jetkvm_fd_text(fb, hf, rx, ay + (ah >= 70 ? 52 : 46), hbuf, white, 0, -2);
    if (m->hero.unit[0] && strcmp(m->hero.unit, "%") != 0) {
        jetkvm_fd_text(fb, &ui_font_font_book16, ox + w - 2, ay + (ah >= 70 ? 52 : 46), m->hero.unit, white, 2, -1);
    }
    jetkvm_fd_meter(fb, (float)rx, (float)(ay + ah - 8), (float)rw, 7.0f,
                    (int)(m->hero.ratio * 100.0f), m->warn ? hot : green, 0x353e5dU, 12, 2.0f);

    int start = ay + ah + 6;
    int rh = (oy + h - start) / 4;
    const uint32_t rcols[4] = {amber, cyan, green, 0xed9ddeU};
    int count = m->compact ? 2 : 4;
    for (int i = 0; i < count; ++i) {
        const theme_metric_t *r = &m->rows[i];
        int yy = start + i * rh;
        int cy = yy + rh / 2;
        uint32_t rc = r->bad ? hot : dark_safe_swatch(r->swatch, rcols[i]);
        jetkvm_fd_line(fb, (float)ox, (float)yy, (float)(ox + w), (float)yy, 1.0f, 0x37415eU, 1.0f);
        if (r->swatch) {
            jetkvm_fd_dot(fb, (float)(ox + 8), (float)cy, 5.2f, white);
            jetkvm_fd_dot(fb, (float)(ox + 8), (float)cy, 3.8f, r->swatch);
        } else {
            jetkvm_fd_icon(fb, r->icon, (float)(ox + 2), (float)(cy - 7), 14.0f, rc, 2.2f);
        }
        jetkvm_fd_text(fb, &ui_font_font_book16, ox + 20, cy + 5, r->name, rc, 0, -1);
        if (r->has_ratio) {
            jetkvm_fd_meter(fb, (float)(ox + 88), (float)(cy - 3), 48.0f, 6.0f,
                            (int)(r->ratio * 100.0f), rc, 0x333655U, 8, 2.0f);
        }
        jetkvm_fd_text(fb, &ui_font_font_book16, ox + w - 2, cy + 5, r->value, white, 2, -1);
    }
}

void jetkvm_screen_themed_face_render(uint16_t *fb_rgb565,
                                      const jetkvm_screen_mac_telemetry_t *t,
                                      bool show_port_bar)
{
    if (fb_rgb565 == NULL || t == NULL) {
        return;
    }
    theme_model_t model;
    build_theme_model(t, &model);

    int ox = 12;
    int oy = show_port_bar ? 40 : 12;
    int w = 216;
    int h = show_port_bar ? 192 : 216;

    switch (t->theme_id) {
    case JETKVM_DECK_THEME_SWIFTUI:
        render_swiftui(fb_rgb565, &model, ox, oy, w, h);
        break;
    case JETKVM_DECK_THEME_MATERIAL:
        render_material(fb_rgb565, &model, ox, oy, w, h);
        break;
    case JETKVM_DECK_THEME_CYBERPUNK:
        render_cyberpunk(fb_rgb565, &model, ox, oy, w, h);
        break;
    case JETKVM_DECK_THEME_VICE_COAST:
        render_vice_coast(fb_rgb565, &model, ox, oy, w, h);
        break;
    case JETKVM_DECK_THEME_BLUEPRINT:
        render_blueprint(fb_rgb565, &model, ox, oy, w, h);
        break;
    case JETKVM_DECK_THEME_PIXEL_GROVE:
    default:
        render_pixel_grove(fb_rgb565, &model, ox, oy, w, h);
        break;
    }
}
