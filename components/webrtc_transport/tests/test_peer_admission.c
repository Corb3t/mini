#include "peer_admission.h"

#include <assert.h>
#include <stdio.h>

static webrtc_peer_admission_budget_t ethernet_budget(void)
{
    return (webrtc_peer_admission_budget_t){
        .internal_admission_floor = 80U * 1024U,
        .dma_admission_floor = 64U * 1024U,
        .psram_admission_floor = 4U * 1024U * 1024U,
        .peer_psram_bytes = 1835008U,
        .peer_psram_largest_block = 1048576U,
        .dtls_reserve_bytes = 10U * 1024U,
        .dtls_link_reserve_bytes = 0U,
    };
}

int main(void)
{
    const webrtc_peer_admission_budget_t budget = ethernet_budget();
    webrtc_peer_admission_verdict_t verdict;

    const webrtc_peer_admission_inputs_t shortfall = {
        .internal_free = 124883U,
        .internal_largest = 40960U,
        .dma_free = 85807U,
        .dma_largest = 32768U,
        .psram_free = 5888704U,
        .psram_largest = 4194304U,
        .detailed_sampled = true,
        .peer_allocated = false,
    };
    webrtc_peer_admission_evaluate(&shortfall, &budget, &verdict);
    assert(verdict.required_psram_bytes == 6029312U);
    assert(verdict.psram_headroom_bytes == -140608);
    assert(!verdict.peer_allocated);
    assert(!verdict.peer_admissible);

    const webrtc_peer_admission_inputs_t exact_fit = {
        .internal_free = 80U * 1024U + 10U * 1024U,
        .internal_largest = 10U * 1024U,
        .dma_free = 64U * 1024U + 10U * 1024U,
        .dma_largest = 10U * 1024U,
        .psram_free = 6029312U,
        .psram_largest = 1048576U,
        .detailed_sampled = true,
        .peer_allocated = false,
    };
    webrtc_peer_admission_evaluate(&exact_fit, &budget, &verdict);
    assert(verdict.psram_headroom_bytes == 0);
    assert(verdict.peer_admissible);

    webrtc_peer_admission_inputs_t fragmented = exact_fit;
    fragmented.psram_free = 6500000U;
    fragmented.psram_largest = 524288U;
    webrtc_peer_admission_evaluate(&fragmented, &budget, &verdict);
    assert(verdict.psram_headroom_bytes == 6500000 - 6029312);
    assert(!verdict.peer_admissible);

    webrtc_peer_admission_inputs_t dma_short = exact_fit;
    dma_short.dma_free = 70000U;
    webrtc_peer_admission_evaluate(&dma_short, &budget, &verdict);
    assert(!verdict.peer_admissible);

    webrtc_peer_admission_inputs_t active_peer = {
        .internal_free = 90000U,
        .internal_largest = 16384U,
        .dma_free = 72000U,
        .dma_largest = 16384U,
        .psram_free = 4700000U,
        .psram_largest = 2097152U,
        .detailed_sampled = true,
        .peer_allocated = true,
    };
    webrtc_peer_admission_evaluate(&active_peer, &budget, &verdict);
    assert(verdict.peer_allocated);
    assert(verdict.peer_admissible);
    assert(verdict.psram_headroom_bytes == 4700000 - 4194304);

    puts("peer_admission host tests: OK");
    return 0;
}
