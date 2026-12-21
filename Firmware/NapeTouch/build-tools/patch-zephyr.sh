set -eu
root="$(cd "$(dirname "$0")" && pwd)"
cd "$root/work/zephyr-src"
if [[ ! -d .git ]]; then git init -q; fi
for f in usb-only slow-systick deferred-pm peripheral-idle adc-cancel; do
  patchfile="$root/base/firmware/zephyr-$f.patch"
  while read -r file; do
    if [[ ! -f "$file" || ! -w "$file" ]]; then exit 1; fi
  done < <(sed -n 's/^+++ b\///p' "$patchfile")
  git apply --ignore-space-change --check "$patchfile"
  git apply --ignore-space-change "$patchfile"
  echo "適用済み $f"
done
