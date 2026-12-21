"""試験用ELFの公開照合項目をこのMacの標準ドライバと比較する。機器への接続なし。"""
from collections import Counter
from pathlib import Path
import plistlib
import struct
import sys

try:
    from elftools.elf.elffile import ELFFile
    from elftools.common.exceptions import ELFError
except ImportError:
    raise SystemExit("pyelftoolsを含むビルド用のPythonで実行してください。")

DRIVER = Path("/System/Library/Extensions/AppleTopCase.kext/Contents/PlugIns/"
              "AppleTopCaseDriverV2.kext/Contents/Info.plist")
SYSTEM = Path("/System/Library/CoreServices/SystemVersion.plist")


def require(ok, text):
    if not ok:
        raise ValueError(text)


def one(items, name):
    values = list(items)
    require(len(values) == 1, f"{name} が一意に見つかりません")
    return values[0]


def hid(data):
    """最上位のアプリケーション用途と、報告の種類・番号別ビット数を求める。"""
    offset = depth = 0
    page = report = bits = count = 0
    local = []
    stack = []
    uses = []
    sizes = Counter()
    while offset < len(data):
        prefix = data[offset]
        offset += 1
        size = (0, 1, 2, 4)[prefix & 3]
        require(prefix != 0xfe and offset + size <= len(data), "未対応または不完全なHID項目")
        value = int.from_bytes(data[offset:offset+size], "little")
        offset += size
        tag = prefix & 0xfc
        if tag == 0x04:
            page = value
        elif tag == 0x08:
            local.append((value >> 16 if size == 4 else page, value & 0xffff))
        elif tag == 0x74:
            bits = value
        elif tag == 0x84:
            report = value
        elif tag == 0x94:
            count = value
        elif tag == 0xa4:
            stack.append((page, report, bits, count))
        elif tag == 0xb4:
            require(stack, "HIDの復帰元がありません")
            page, report, bits, count = stack.pop()
        elif tag == 0xa0:
            if depth == 0 and value == 1:
                require(local, "HID用途がありません")
                uses.append(local[0])
            depth += 1
        elif tag == 0xc0:
            depth -= 1
            require(depth >= 0, "HIDの階層が不正です")
        elif tag in (0x80, 0x90, 0xb0):
            require(depth and bits and count, "報告サイズが不正です")
            sizes[tag, report] += bits * count
        if prefix & 0x0c == 0:
            local.clear()
    require(uses and not depth and not stack, "未完のHID記述子")
    return uses, sizes


def inspect(elf):
    require(elf.elfclass == 32 and elf.little_endian and elf["e_machine"] == "EM_ARM",
            "対象のARM ELFではありません")
    table = elf.get_section_by_name(".symtab")
    require(table is not None, "シンボル付きのELFが必要です")
    symbols = list(table.iter_symbols())

    def symbol(name):
        return one((s for s in symbols if s.name == name), name)

    def raw(s):
        section = elf.get_section(s["st_shndx"])
        pos = (s["st_value"] & ~int(s["st_info"]["type"] == "STT_FUNC")) - section["sh_addr"]
        require(0 <= pos < pos + s["st_size"] <= section["sh_size"], "ELFの記述範囲が不正です")
        return section.data()[pos:pos + s["st_size"]]

    common = raw(symbol("common_desc"))
    require(common[:2] == bytes([18, 1]) and common[18:20] == bytes([9, 2]), "USB記述子が不正です")
    vendor, product = struct.unpack_from("<HH", common, 8)
    config = common[23]
    print(f"ELF USB {vendor:04X}:{product:04X}　構成 {config}　シリアル索引初期値 {common[16]}")
    require((vendor, product) == (0x05ac, 0x0265), "試験用のUSB識別子と一致しません")
    # 文字列の値は表示しない。Zephyrは起動後に索引を上書きできる。
    strings = raw(symbol("string_descr"))
    lengths = []
    while strings:
        n = strings[0]
        require(2 <= n <= len(strings) and strings[1] == 3, "USB文字列の区切りが不正です")
        lengths.append(n)
        strings = strings[n:]
    require(common[16] == 0 or (common[16] < len(lengths) and lengths[common[16]] == 2),
            "シリアル用の文字列が空ではありません")
    print("個体番号の文字列なし。実行時の索引は静的検査の対象外です。")
    # Zephyrのusb_fix_descriptorが起動時に各インターフェースを格納順で採番する。
    cfgs = sorted((s for s in symbols if s.name.startswith("hid_cfg_")), key=lambda s: s["st_value"])
    require(len(cfgs) == 3, "想定したHID数と異なります")
    ro = elf.get_section_by_name("rodata")
    require(ro is not None, "定数領域がありません")
    uses = []
    for i, name in enumerate(("nt_management_descriptor", "description", "descriptor")):
        require(cfgs[i].name == f"hid_cfg_{i}", "HIDの配置順が異なります")
        cfg = raw(cfgs[i])
        require(cfg[:2] == bytes([9, 4]) and cfg[2] in (0, i) and cfg[3] == 0 and cfg[5] == 3 and
                cfg[9:11] == bytes([9, 0x21]) and cfg[15] == 0x22, "HIDインターフェースが不正です")
        # 自作ELFの登録関数にあるリトルエンディアンの定数参照を照合する。
        # 最適化で参照が消えた場合は対応関係を推測しない。
        literal = f"HID_{i}".encode() + bytes(1)
        at = ro.data().find(literal)
        require(at >= 0, f"HID_{i} の名前がありません")
        hid_ref = struct.pack("<I", ro["sh_addr"] + at)
        pairs = []
        for f in symbols:
            if f["st_info"]["type"] != "STT_FUNC" or not f["st_size"] or not (
                    f.name == "main" or f.name.startswith(("nt_", "nape_mouse_usb_init"))):
                continue
            body = raw(f)
            if hid_ref in body:
                for s in symbols:
                    if s.name == name and struct.pack("<I", s["st_value"]) in body:
                        pairs.append((f.name, s))
        owner, obj = one(pairs, f"HID_{i} と {name} の共通参照")
        usage, sizes = hid(raw(obj))
        uses.append(usage)
        print(f"HID_{i}　{owner} → {name}　用途 " +
              "、".join(f"{p:04X}:{u:02X}" for p, u in usage))
        if i == 0:
            control = sizes
        if i == 1:
            require(usage==[(1,2),(13,5),(0xff00,12)],"マウス、タッチパッド、拡張入力の用途が不一致です")
            require(sizes[0x80,2]==7*8 and sizes[0x80,0x3f]==16*8,"通常入力の宣言長が不一致です")
            bits = sizes[0x80,0x44]
            require(bits in (38 * 8, 47 * 8), "拡張入力の領域が不一致です")
            length = bits // 8 + 1
            fingers = (length - 12) // 9
            expected = {(0xb0,0xf1):16, (0xb0,0xf2):128}
            if fingers == 4:
                expected[0xb0,0xf3] = 128
                expected[0xb0,0xf4] = 128
                if any(s.name == "nt_settings_put" for s in symbols):
                    expected[0xb0,0xe5] = 504
                    print("設定E5はIDを含め64バイト、保守F2と別番号です。")
            require(control == expected, "照会・保守・固定試験の制御報告が不一致です")
            for number, size in ((1, 4), (2, 1), (0x99, 2), (0xd9, 16), (0xdb, 75)):
                require(sizes[0xb0, number] == size * 8, f"機能報告{number:02X}の長さが不一致です")
            print(f"報告2は基本8バイト。拡張領域は{fingers}接点・番号込み{length}バイト。機能報告01・02・99・D9・DBの宣言長が一致。")
        if i == 2:
            require(usage[0] == (1, 1) and (1,2) not in usage and (1, 6) in usage,
                    "通常ポインタ・キーボードの用途を確認できません")
    return vendor, product, config, uses


def compare(vendor, product, config, uses):
    driver = plistlib.loads(DRIVER.read_bytes())
    os_info = plistlib.loads(SYSTEM.read_bytes())
    print(f"macOS {os_info['ProductVersion']} ({os_info['ProductBuildVersion']})　"
          f"AppleTopCaseDriverV2 {driver['CFBundleVersion']}")
    records = driver["IOKitPersonalities"].values()
    for i, event_class in enumerate(("AppleDeviceManagementHIDEventService",
                                     "AppleMultitouchTrackpadHIDEventDriver")):
        usb = one((v for v in records if v.get("IOProviderClass") == "IOUSBHostInterface" and
                   v.get("IOClass") == "AppleUSBTopCaseHIDDriver" and v.get("idVendor") == vendor and
                   product in v.get("idProductArray", []) and v.get("bConfigurationValue") == config and
                   v.get("bInterfaceNumber") == i), f"USB照合条件 {i}")
        event = one((v for v in records if v.get("IOProviderClass") == "IOHIDInterface" and
                     v.get("IOClass") == event_class and v.get("VendorID") == vendor and
                     product in v.get("ProductIDArray", [])), event_class)
        expected = [(u["DeviceUsagePage"], u["DeviceUsage"]) for u in event["DeviceUsagePairs"]]
        require(uses[i][0] in expected, f"HID_{i}の主用途がOS条件と異なります")
        print(f"構成{usb['bConfigurationValue']}・番号{i}のUSB条件と{event_class}の主用途が一致")
        if any(pair in expected for pair in uses[2]):
            print("注意　通常入力のHID_2にも同じ用途があります。実際のドライバ選択は未確認です。")
    print("静的な照合のみ。実行時の列挙、ドライバの接続、操作スペースの動作は未確認です。")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("引数に試験用のzephyr.elfを指定してください")
    try:
        with Path(sys.argv[1]).open("rb") as fp:
            compare(*inspect(ELFFile(fp)))
    except (OSError, ValueError, KeyError, ELFError, struct.error) as error:
        raise SystemExit(f"照合未達　{error}")
