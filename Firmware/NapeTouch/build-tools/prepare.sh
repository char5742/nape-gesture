#!/bin/bash
# Apple Silicon 用。空の専用作業フォルダで実行する。実機やOS設定は対象外。
set -eu
cd "$(dirname "$0")"
test "$(uname -s)-$(uname -m)" = Darwin-arm64
for tool in uv curl shasum tar make git bison flex; do command -v "$tool" >/dev/null; done
for p in base work arm home .venv tmp dtc-src; do
    if [[ -e "$p" || -L "$p" ]]; then echo "既存の作業領域です。別の空フォルダを使ってください。"; exit 1; fi
done
mkdir work home tmp
export HOME="$PWD/home" TMPDIR="$PWD/tmp" XDG_CACHE_HOME="$PWD/home/cache"
export UV_CACHE_DIR="$HOME/uv" UV_PYTHON_INSTALL_DIR="$HOME/python" UV_TOOL_DIR="$HOME/uvtools" UV_PYTHON_BIN_DIR="$HOME/bin"
export PYTHONDONTWRITEBYTECODE=1 PYTHONNOUSERSITE=1
obtain() {
  local url="$1" dest="$2" digest="$3"
  local archive="tmp/${url##*/}"
  if [[ -n "${NAPE_ARCHIVE_DIR:-}" && -f "$NAPE_ARCHIVE_DIR/${url##*/}" ]]; then
      archive="$NAPE_ARCHIVE_DIR/${url##*/}"
  else
      curl --proto '=https' --proto-redir '=https' -fsSL --retry 2 "$url" -o "$archive"
  fi
  test "$(shasum -a 256 "$archive" | cut -d' ' -f1)" = "$digest"
  mkdir "$dest"
  tar -xf "$archive" --strip-components=1 -C "$dest"
}
ghroot=https://codeload.github.com
obtain "$ghroot/jrymk/nape-pro-custom-firmware/tar.gz/bdbfefd80e6cccedc60f43e9568dc50bc29bd16c" base 83a50548ce47d4d7703151c263005a20b3fefb4c6acba18f4ad960386bd88716
obtain "$ghroot/Keychron/zephyr/tar.gz/2c11634850f7d6b04e55a253d4506a6e7c8bd673" work/zephyr-src 46b7c8aa8335d012e8f61405bdd1ec2ed758af0e22432fcfe5b9e0bfedb797af
obtain "$ghroot/Keychron/hal_realtek/tar.gz/3c8e0bf787d80bc98c0fe4041f660ee1bf091206" work/realtek-hal f5a0eb19c05f41cf5e238a3d10224f9ce150d7bdaca6a4c28778e662edbecab4
obtain "$ghroot/zephyrproject-rtos/cmsis/tar.gz/5a00331455dd74e31e80efa383a489faea0590e3" work/cmsis 63f314b2090805aaf8100ec0c10b8e35532f53d7ef64b5366a9fdf146d1c742b
obtain "$ghroot/zephyrproject-rtos/tinycrypt/tar.gz/3e9a49d2672ec01435ffbf0d788db6d95ef28de0" work/tinycrypt 56af8bc9ac0dbcebe9e80356deed5a25920b7ebd8605b01990ac22284daa8872
obtain https://www.kernel.org/pub/software/utils/dtc/dtc-1.7.2.tar.xz dtc-src 92d8ca769805ae1f176204230438fe52808f4e1c7944053c9eec0e649b237539
obtain https://developer.arm.com/-/media/Files/downloads/gnu/13.3.rel1/binrel/arm-gnu-toolchain-13.3.rel1-darwin-arm64-arm-none-eabi.tar.xz arm fb6921db95d345dc7e5e487dd43b745e3a5b4d5c0c7ca4f707347148760317b4
bash patch-zephyr.sh
make -C dtc-src -j4 NO_PYTHON=1 NO_YAML=1 NO_VALGRIND=1 WARNINGS="-Wall -Wpointer-arith" dtc
uv venv --python 3.12.10 .venv
uv pip install --python "$PWD/.venv/bin/python" -r base/requirements-build.txt
