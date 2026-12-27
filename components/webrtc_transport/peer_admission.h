#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t internal_free;
    uint32_t internal_largest;
    uint32_t dma_free;
    uint32_t dma_largest;
    uint32_t psram_free;
    uint32_t psram_largest;
    bool detailed_sampled;
    bool peer_allocated;
} webrtc_peer_admission_inputs_t;

typedef struct {
    uint32_t internal_admission_floor;
    uint32_t dma_admission_floor;
    uint32_t psram_admission_floor;
    uint32_t peer_psram_bytes;
    uint32_t peer_psram_largest_block;
    uint32_t dtls_reserve_bytes;
    uint32_t dtls_link_reserve_bytes;
} webrtc_peer_admission_budget_t;

typedef struct {
    bool peer_allocated;
    bool peer_admissible;
    uint32_t required_psram_bytes;
    int32_t psram_headroom_bytes;
} webrtc_peer_admission_verdict_t;

void webrtc_peer_admission_evaluate(
    const webrtc_peer_admission_inputs_t *in,
    const webrtc_peer_admission_budget_t *budget,
    webrtc_peer_admission_verdict_t *out);
