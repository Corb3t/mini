#pragma once

#include <stdint.h>

#define JETKVM_METIC_COVER_DIM 96U
#define JETKVM_METIC_COVER_COUNT 3U

typedef struct {
    const char *slug;
    const uint16_t *palette_rgb565;
    const uint8_t *indices;
} jetkvm_metic_cover_asset_t;

const jetkvm_metic_cover_asset_t *jetkvm_metic_cover_get(uint8_t cover_id);
