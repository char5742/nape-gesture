"""実機を使わず、上流のメモリ上の記憶域を使って初回設定と復元を試験する。"""
from hashlib import sha256
from pathlib import Path
from subprocess import run
from sys import argv
from tempfile import TemporaryDirectory

if len(argv) not in (3,4):
    raise SystemExit("結合済み作業フォルダとTinyCryptのソースフォルダを指定してください")
here = Path(__file__).resolve().parent
root, tiny = Path(argv[1]).resolve() / "firmware", Path(argv[2]).resolve() / "lib"
test = (root/"tests/storage_test.c").read_bytes()
if sha256(test).hexdigest() != "94d4901a690957714b2e0f30624de5e3fc3ba3e3e43f6e7a9aa6f0551340943a":
    # 試験用の土台も固定版に限定する。
    raise SystemExit("模擬記憶域の版が異なります")
with TemporaryDirectory() as d:
    directory = Path(d)
    (directory/"store.inc").write_bytes(test.split(b"int main(")[0])
    common = ["cc","-std=c11","-DNAPE_MAIN=1","-fsanitize=undefined","-fsanitize-trap=undefined",
              "-I",root/"include","-I",root/"tests/stubs","-I",tiny/"include","-I",directory]
    files = [root/"src"/(s+".c") for s in ("service","config_store","profile_config","input_engine","profile_history")]
    if (root/"src/nt_store.c").is_file():
        files[-1]=root/"src/nt_store.c"
    files.extend([tiny/"source/sha256.c",tiny/"source/utils.c"])
    for source in [root/"tests/storage_test.c",here/"test_storage.c"]:
        run([*common,source,*files,"-o",directory/"check"],check=True)
        args=argv[3:] if source.name=="test_storage.c" else []
        run([directory/"check",*args],check=True)
