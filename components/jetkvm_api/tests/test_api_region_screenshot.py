#!/usr/bin/env python3

from pathlib import Path
import subprocess
import tempfile


REPO_ROOT = Path(__file__).resolve().parents[3]
HTTP_C = (REPO_ROOT / "components/webrtc_transport/api_http.c").read_text()
MCP_C = (REPO_ROOT / "components/webrtc_transport/api_mcp.c").read_text()

run_shot = HTTP_C[
    HTTP_C.index("static void run_screenshot("):
    HTTP_C.index("static void free_job(")
]
assert "api_screenshot_view_region(" in run_shot
assert "sizes_only" not in run_shot

zoom = MCP_C[
    MCP_C.index("static bool tool_zoom("):
    MCP_C.index("static int compare_names(")
]
assert "api_screenshot_view_region(" in zoom
assert "screen_view(" not in zoom

fn_block = HTTP_C[
    HTTP_C.index("const char *api_screenshot("):
    HTTP_C.index("static void report_input_activity(")
]

harness = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "jetkvm_api_core.h"

#define API_SCREENSHOT_TIMEOUT_MS 2000U

typedef int esp_err_t;
#define ESP_OK 0

#include "jetkvm_video.h"

static unsigned s_calls;
static jetkvm_video_screenshot_result_t s_forced_result = JETKVM_VIDEO_SCREENSHOT_OK;
static uint16_t s_last_crop[4];

jetkvm_video_screenshot_result_t jetkvm_video_screenshot(
    const jetkvm_video_screenshot_request_t *request,
    jetkvm_video_screenshot_t *screenshot)
{
    s_calls++;
    *screenshot = (jetkvm_video_screenshot_t){0};
    if (s_forced_result != JETKVM_VIDEO_SCREENSHOT_OK) {
        return s_forced_result;
    }
    screenshot->source_width = 1920U;
    screenshot->source_height = 1080U;
    screenshot->shown_width = 1920U;
    screenshot->shown_height = 1072U;
    screenshot->width = 1200U;
    screenshot->height = 670U;
    uint16_t cx = request->crop_x;
    uint16_t cy = request->crop_y;
    uint16_t cw = request->crop_width;
    uint16_t ch = request->crop_height;
    if (request->resolve_crop != NULL &&
        !request->resolve_crop(request->resolve_crop_ctx, screenshot,
                               &cx, &cy, &cw, &ch)) {
        return JETKVM_VIDEO_SCREENSHOT_INVALID_REGION;
    }
    s_last_crop[0] = cx;
    s_last_crop[1] = cy;
    s_last_crop[2] = cw;
    s_last_crop[3] = ch;
    return JETKVM_VIDEO_SCREENSHOT_OK;
}

''' + fn_block + r'''

int main(void)
{
    jetkvm_video_screenshot_t shot = {0};
    jetkvm_api_screen_t screen = {0};
    jetkvm_api_region_t source = {0};
    bool invalid = false;

    const jetkvm_api_region_t valid = {.x = 300, .y = 100, .width = 600, .height = 335};
    s_calls = 0U;
    assert(api_screenshot_view_region(&valid, &shot, &screen, &source, &invalid) == NULL);
    assert(s_calls == 1U && !invalid);
    assert(screen.view_width == 1200 && screen.view_height == 670);
    assert(s_last_crop[0] == (uint16_t)source.x && s_last_crop[1] == (uint16_t)source.y);
    assert(s_last_crop[2] == (uint16_t)source.width && s_last_crop[3] == (uint16_t)source.height);
    assert(source.x == 480 && source.width == 960);

    const jetkvm_api_region_t outside = {.x = 0, .y = 0, .width = 1202, .height = 10};
    s_calls = 0U;
    assert(api_screenshot_view_region(&outside, &shot, &screen, &source, &invalid) != NULL);
    assert(s_calls == 1U && invalid);
    assert(screen.view_width == 1200 && screen.view_height == 670);

    s_forced_result = JETKVM_VIDEO_SCREENSHOT_NO_SIGNAL;
    s_calls = 0U;
    const char *reason = api_screenshot_view_region(&outside, &shot, &screen, &source, &invalid);
    assert(s_calls == 1U && !invalid);
    assert(reason != NULL && strcmp(reason, "the connected computer sends no picture") == 0);
    return 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    root = Path(directory)
    (root / "esp_err.h").write_text("#pragma once\ntypedef int esp_err_t;\n#define ESP_OK 0\n")
    c_file = root / "test.c"
    binary = root / "test"
    c_file.write_text(harness)
    subprocess.run(
        [
            "cc", "-std=c11", "-D_POSIX_C_SOURCE=200809L",
            "-Wall", "-Wextra", "-Werror",
            "-fsanitize=address,undefined",
            f"-I{root}",
            f"-I{REPO_ROOT / 'components/jetkvm_api/include'}",
            f"-I{REPO_ROOT / 'components/jetkvm_video/include'}",
            f"-I{REPO_ROOT / 'components/webrtc_transport/include'}",
            str(REPO_ROOT / "components/jetkvm_api/api_core.c"),
            str(c_file), "-o", str(binary),
        ],
        check=True,
    )
    subprocess.run([str(binary)], check=True)

print("Single-frame region and zoom screenshot capture: OK")
