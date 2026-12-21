"""固定版の公開USB実装を一時ディレクトリ内で試験する。外部のソースは同梱しない。"""
from pathlib import Path
import hashlib, subprocess, sys, tempfile

here = Path(__file__).resolve().parent
if len(sys.argv) != 2:
    raise SystemExit("引数に指定版のZephyrルートを指定してください")
root=Path(sys.argv[1])
def take(path, checksum, spans):
    data=(root/path).read_bytes()
    if hashlib.sha256(data).hexdigest()!=checksum:
        raise SystemExit("対象ソースの版が異なります　"+path)
    lines=data.decode().splitlines(keepends=True)
    return ''.join(''.join(lines[a-1:b]) for a,b in spans)

pieces=take("drivers/usb/device/usb_dc_rtl87x2g.c",
            "8b44376caee88b0cab96432c85fe79d8dcaed7dc6abfdaa05a0a8b2dcb5b9bc9",
            [(42,61),(1323,1350)])
pieces+=take("subsys/usb/device/usb_descriptor.c",
             "66e7da0ff82f63492f697f3bd131abbf0e50b362b59689178dc722307bde0b04",
             [(226,277),(538,578)])
pieces+=take("subsys/usb/device/class/hid/core.c",
             "f575f3dccd4e165d2c502fc103cfbec3870a7b458673a4db5d9a3a8b2275c036",
             [(437,500),(554,596),(692,706)])
with tempfile.TemporaryDirectory() as d:
    (Path(d)/"zephyr.inc").write_text(pieces)
    exe=Path(d)/"usb"
    for defines in ([],["-DNT_COMPAT"],["-DNT_COMPAT","-DNT_FINGERS=4"],["-DNT_COMPAT","-DNT_FINGERS=4","-DNT_LAUNCHER"]):
        subprocess.run(["cc",*defines,"-std=c11","-Wall","-Wextra","-Werror","-fstack-protector-strong",
                    "-fsanitize=undefined","-fsanitize-trap=undefined","-I",d,
                    "test_routes.c","nt_touch.c","nt_packet.c","nt_scroll.c","-o",exe],cwd=here,check=True)
        subprocess.run([exe],check=True)
