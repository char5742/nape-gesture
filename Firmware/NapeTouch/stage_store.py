"""所有者情報、保守処理と設定の配置が固定版と一致する場合だけ結合する。"""
from hashlib import sha256
from pathlib import Path

HERE = Path(__file__).resolve().parent
HASHES = {
    "include/service.h": "92d422ce453a411211026dcce4755766083c2a297a9ab8ff6e89b0b2f7c5249b",
    "src/service.c": "a7601d95df4bca9447634a52f3b0dd62adcc326c30c29dbe9eab97df496ac188",
    "include/profile_config.h": "c6019321c42e811f8f1dd6742b7c11d3e23d7f1c530c1148e5fc5eb713e616c1",
    "src/config_store.c": "97a9f6b05a356168c604956a09566c4e47f6ac98893c7b00b7e670d7fbb9212b",
    "src/profile_config.c": "6945532eb0d64027eb636dc8d838b1c026834abcccf04c6a7329fb5adf24680d",
    "src/profile_history.c": "a430cb939a7b7022b80b947549f547d1cda7dfd0fa9f30257b4c77244db3d331",
    "src/bond_storage.c": "98d47c2eab05bb97b64cd4468bdc5190be9c669206bbe4685db72f420b8436c6",
    "boards/arm/nape_pro/nape_pro.dts": "463b84ce05b1d0d1f0b66d11decedbd869456f641abf0fe350eb8e5bc15d0e0b",
    "bluetooth.overlay": "00d07a5962c83d5180fa799c82df179f052050cc4416a3a159bffdb7f03d3808",
    "combined.overlay": "2650277882fe3ee63fac38d6d79357a6204d98c34dd44e9a7652e438061c9681",
}

def integrate_store(files):
    for key, digest in HASHES.items():
        if sha256(files.get(key, b"")).hexdigest() != digest:
            raise SystemExit("保存領域を確認した版と不一致　" + key)
    cmake = files.get("CMakeLists.txt", b"")
    if (sha256(cmake[:2039]).hexdigest() !=
            "14bf99d36993882375568441139d909cef7a2c3c42eb519a7aef34e20309745f"
            or cmake.count(b"target_compile_definitions(app PRIVATE NT_COMPAT=1 NT_FINGERS=4)\n") != 1
            or cmake.count(b"src/profile_history.c") != 1 or b"nt_store.c" in cmake):
        raise SystemExit("保存機能は固定版の4接点互換構成専用です")
    additions = {}
    for key in ("src/nt_store.c", "include/nt_store.h"):
        if key in files:
            raise SystemExit("保存機能が既にあります　" + key)
        additions[key] = (HERE / Path(key).name).read_bytes()
    files.update(additions)
    # 履歴だけを独立して消去する旧実装を同時にリンクしない。
    files["CMakeLists.txt"] = cmake.replace(b"src/profile_history.c", b"src/nt_store.c")
