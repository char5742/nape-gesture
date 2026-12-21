#!/bin/sh
# USBを開かずに、設定・物理入力・端点出力・Web画面を結合して検査する。
set -eu
cd "$(dirname "$0")"
dir=$(mktemp -d)
trap 'test ! -f "$dir/host" || unlink "$dir/host"; rmdir "$dir"' EXIT
run_case() {
    cc -std=c11 -DNT_FINGERS=4 -O2 -Wall -Wextra -Werror -pedantic \
       -fsanitize=undefined -fsanitize-trap=undefined -fstack-protector-strong "$@" -o "$dir/host"
    "$dir/host"
}
sh test.sh
sh test_usb/test.sh
run_case nt_angle.c test_angle.c -lm
run_case nt_packet.c nt_scroll.c test_scroll.c
run_case nt_angle.c nt_scroll.c nt_touch.c nt_packet.c test_map.c
run_case -DNT_USB_HOST_TEST nt_settings.c test_settings.c
swift maintenance.swift --test
node --test ../../Launcher/test-transport.mjs ../../Launcher/test-ui.mjs
