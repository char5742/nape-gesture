"""実機に接続せず、結合済みの履歴・設定処理を模擬NOR上で試験する。"""
from hashlib import sha256
from pathlib import Path
from subprocess import run
from sys import argv
from tempfile import TemporaryDirectory

if len(argv) != 3:
    raise SystemExit("結合済み作業フォルダとTinyCryptのフォルダを指定してください")
here = Path(__file__).resolve().parent
root = Path(argv[1]).resolve() / "firmware"
tiny = Path(argv[2]).resolve() / "lib"
test = (root / "tests/storage_test.c").read_bytes()
if sha256(test).hexdigest() != "94d4901a690957714b2e0f30624de5e3fc3ba3e3e43f6e7a9aa6f0551340943a":
    raise SystemExit("模擬記憶域の版が異なります")
for path in ("src/nt_store.c", "include/nt_store.h"):
    if (root / path).read_bytes() != (here / Path(path).name).read_bytes():
        raise SystemExit("結合した保存処理が作業中のソースと異なります")
cmake = (root / "CMakeLists.txt").read_bytes()
if b"src/profile_history.c" in cmake or cmake.count(b"src/nt_store.c") != 1:
    raise SystemExit("履歴の書込経路が一つになっていません")
with TemporaryDirectory() as tmp:
    d = Path(tmp)
    (d / "store.inc").write_bytes(test.split(b"int main(")[0])
    files = [root / "src" / (s + ".c") for s in
             ("service", "config_store", "profile_config", "input_engine", "nt_store")]
    run(["cc", "-std=c11", "-DNAPE_MAIN=1", "-fsanitize=undefined",
         "-fsanitize-trap=undefined", "-I", root / "include", "-I", root / "tests/stubs",
         "-I", tiny / "include", "-I", d, here / "test_store.c", *files,
         tiny / "source/sha256.c", tiny / "source/utils.c", "-o", d / "check"], check=True)
    run([d / "check"], check=True)
