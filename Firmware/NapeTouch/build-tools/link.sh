#!/bin/bash
# ソースと出力先を作業領域に限定してELFまでビルドする。梱包と実機操作は行わない。
set -eu
cd "$(dirname "$0")"
ROOT="$PWD"
src="${1:-base}"
out="${2:-link-base}"
case "$src" in *[!a-zA-Z0-9_-]*) echo '作業用の展開フォルダ名を指定してください'; exit 1;; esac
case "$out" in link-[a-zA-Z0-9_]* ) ;; *) echo 'link-で始まる出力フォルダ名を指定してください'; exit 1;; esac
case "$out" in *[!a-zA-Z0-9_-]*) exit 1;; esac
test -d "$ROOT/$src/firmware"
test ! -L "$ROOT/$src"
test ! -L "$ROOT/$out"
export HOME="$ROOT/home" TMPDIR="$ROOT/tmp" XDG_CACHE_HOME="$ROOT/home/cache"
export PATH="$ROOT/.venv/bin:$ROOT/arm/bin:$ROOT/dtc-src:$PATH"
export PYTHONDONTWRITEBYTECODE=1
export PYTHONNOUSERSITE=1
export ZEPHYR_BASE="$ROOT/work/zephyr-src" ZEPHYR_TOOLCHAIN_VARIANT=gnuarmemb GNUARMEMB_TOOLCHAIN_PATH="$ROOT/arm"
export CCACHE_DISABLE=1
firm="$ROOT/$src/firmware"
work="$ROOT/work"
extra="$firm/radio.conf;$firm/main.conf"
extraArgs=()
if [[ "${3:-}" == combined ]]; then
  extra="$firm/bluetooth.conf;$firm/radio.conf;$firm/main.conf;$firm/combined.conf"
  extraArgs=("-DDTC_OVERLAY_FILE=$firm/combined.overlay" "-DNAPE_RTL_BT_DRIVER=$work/realtek-hal/bee/drivers/bluetooth")
fi
test -x "$ROOT/arm/bin/arm-none-eabi-gcc"
"$ROOT/.venv/bin/cmake" -G Ninja -S "$firm" -B "$ROOT/$out" \
  -DBOARD=nape_pro -DBUILD_VERSION=2c11634850f7 -DNAPE_MAIN=ON -DNAPE_LED_TEST=OFF \
  "-DZEPHYR_MODULES=$work/cmsis;$work/realtek-hal;$work/tinycrypt" \
  "-DPYTHON_EXECUTABLE=$ROOT/.venv/bin/python" "-DEXTRA_CONF_FILE=$extra" \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  ${extraArgs[@]+"${extraArgs[@]}"}
"$ROOT/.venv/bin/cmake" --build "$ROOT/$out" --target zephyr/zephyr.elf --parallel 6
"$ROOT/arm/bin/arm-none-eabi-size" "$ROOT/$out/zephyr/zephyr.elf"
