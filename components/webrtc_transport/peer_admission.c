#include "peer_admission.h"

#include <limits.h>
#include <string.h>

static int32_t clamp_i32(int64_t value)
{
    if (value > INT32_MAX) {
        return INT32_MAX;
    }
    if (value < INT32_MIN) {
        return INT32_MIN;
    }
    return (int32_t)value;
}

void webrtc_peer_admission_evaluate(
    const webrtc_peer_admission_inputs_t *in,
    const webrtc_peer_admission_budget_t *budget,
    webrtc_peer_admission_verdict_t *out)
{
    if (!in || !budget || !out) {
        return;
    }
    memset(out, 0, sizeof(*out));
    const uint64_t required_psram =
        (uint64_t)budget->psram_admission_floor + (uint64_t)budget->peer_psram_bytes;
    out->required_psram_bytes =
        required_psram > UINT32_MAX ? UINT32_MAX : (uint32_t)required_psram;
    out->peer_allocated = in->peer_allocated;
    if (in->peer_allocated) {
        out->psram_headroom_bytes = clamp_i32(
            (int64_t)in->psram_free - (int64_t)budget->psram_admission_floor);
        out->peer_admissible = true;
        return;
    }
    out->psram_headroom_bytes = clamp_i32(
        (int64_t)in->psram_free - (int64_t)required_psram);
    const uint64_t dtls_total =
        (uint64_t)budget->dtls_reserve_bytes + (uint64_t)budget->dtls_link_reserve_bytes;
    const bool psram_ok =
        (uint64_t)in->psram_free >= required_psram &&
        (!in->detailed_sampled || in->psram_largest >= budget->peer_psram_largest_block);
    const bool internal_ok =
        (uint64_t)in->internal_free >=
            (uint64_t)budget->internal_admission_floor + dtls_total &&
        (!in->detailed_sampled || in->internal_largest >= budget->dtls_reserve_bytes);
    const bool dma_ok =
        (uint64_t)in->dma_free >=
            (uint64_t)budget->dma_admission_floor + dtls_total &&
        (!in->detailed_sampled || in->dma_largest >= budget->dtls_reserve_bytes);
    out->peer_admissible = psram_ok && internal_ok && dma_ok;
}
