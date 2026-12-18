#!/usr/bin/env bash
set -euo pipefail
dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
comp="$(cd "$dir/.." && pwd)"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

mkdir -p "$tmp/inc"
cp "$dir/mac_faces_host_lvgl.h" "$tmp/inc/lvgl.h"

cc -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-variable \
  -DJETKVM_MAC_FACES_HOST_TEST -DJETKVM_DECK_NO_LVGL -DLV_LVGL_H_INCLUDE_SIMPLE=1 \
  -I"$tmp/inc" -I"$comp/include" -I"$comp" -I"$dir" \
  "$dir/test_mac_faces_render.c" \
  "$comp/jetkvm_screen_deck.c" \
  "$comp/jetkvm_screen_orientation.c" \
  "$comp/jetkvm_screen_mac_faces.c" \
  "$comp/jetkvm_screen_homelab_faces.c" \
  "$comp/jetkvm_screen_themes.c" \
  "$comp/jetkvm_screen_meticulous.c" \
  "$comp/assets/meticulous_covers.c" \
  "$comp/ui/fonts/ui_font_font_book16.c" \
  "$comp/ui/fonts/ui_font_font_book18.c" \
  "$comp/ui/fonts/ui_font_font_book20.c" \
  "$comp/ui/fonts/ui_font_font_book24.c" \
  "$comp/ui/fonts/ui_font_font_bold30.c" \
  "$comp/assets/font_bold20.c" \
  "$comp/assets/font_display_bold34.c" \
  "$comp/assets/font_display_bold46.c" \
  -lm -o "$tmp/test_mac_faces_render"

"$tmp/test_mac_faces_render" "${1:-}"
