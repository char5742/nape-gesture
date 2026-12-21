#!/bin/sh
set -eu
cd "$(dirname "$0")"
work=$(mktemp -d)
trap 'test ! -f "$work/test" || unlink "$work/test"; rmdir "$work"' EXIT
for mode in "" "-DNT_COMPAT"; do
  for fingers in 3 4; do
    cc -std=c11 -DNT_USB_HOST_TEST $mode -DNT_FINGERS="$fingers" -Wall -Wextra -Werror -pedantic \
      -fsanitize=undefined -fsanitize-trap=undefined -fstack-protector-strong -fno-omit-frame-pointer \
      ../nt_packet.c ../nt_usb.c test_usb.c -o "$work/test"
    "$work/test"
  done
done
