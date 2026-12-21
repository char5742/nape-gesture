#!/bin/sh
set -eu
cd "$(dirname "$0")"
folder=$(mktemp -d)
trap 'rm -f "$folder/test"; rmdir "$folder"' EXIT
for fingers in 3 4; do
echo "接点数 $fingers"
cc -DNT_FINGERS="$fingers" -std=c11 -Wall -Wextra -Werror -pedantic -fno-omit-frame-pointer \
    -fsanitize=undefined -fsanitize-trap=undefined -fstack-protector-strong nt_packet.c nt_touch.c test_touch.c -o "$folder/test"
"$folder/test"
cc -DNT_FINGERS="$fingers" -std=c11 -Wall -Wextra -Werror -pedantic -fno-omit-frame-pointer \
    -fsanitize=undefined -fsanitize-trap=undefined -fstack-protector-strong nt_packet.c test_packet.c -o "$folder/test"
"$folder/test"
done
cc -DNT_FINGERS=4 -std=c11 -Wall -Wextra -Werror -pedantic -fno-omit-frame-pointer \
    -fsanitize=undefined -fsanitize-trap=undefined -fstack-protector-strong nt_packet.c nt_touch.c test_demo.c -o "$folder/test"
"$folder/test"
