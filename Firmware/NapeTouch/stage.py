"""検査済みの指定版の別コピーにだけ結合する。機器や配布ファイルは操作しない。"""
import hashlib
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
# bdbfefd80e6cccedc60f43e9568dc50bc29bd16c の接続対象を固定する。
SOURCES = {
    "CMakeLists.txt": "14bf99d36993882375568441139d909cef7a2c3c42eb519a7aef34e20309745f",
    "src/main.c": "7bbf16a429caba6f19cd0875e5ac0fc316f27befcacad243e712f331b6f4a894",
    "src/runtime.c": "8c1b68060890066812b0aedf6e65b63dac43dbc25e2f235d88c6b5c6f1913fe4",
    "main.conf": "3560934bcbe4908868a38d00c7644573e15b2e7051c8bbebfc4ff6c0d96124c9",
    "prj.conf": "6e7cbf6496e0430e17c1d498f5c8381403684a37a0ac4aeaa4f05529ec96c942",
    "drivers/board_input.c": "066f016d5702809e859fd3caf75a1e19117d7b392450b1acfe2f5583a4b27411",
    "src/input_engine.c": "6fa68d550e45cea6069e6bd02176b781ef16ab27e8e33f2f1df78f283d4f903d",
    "src/report_transport.c": "8e633c1487fb2c657dfe8e99126b58c1ec2b38310264e5aef88e1654d56694d3",
}

def integrate(name, raw, compat, fingers=3):
    if compat and name=='src/report_transport.c':
        if raw.count(b'"HID_1"') != 1:
            raise SystemExit("通常マウスの接続先を確認できません")
        # 実機では同一のマウス用途に標準トラックパッドドライバが二重に接続した。
        # 通常入力を相対ポインタに限定し、接点側だけにマウス用途を残す。
        mouse = b'0x05, 1, 0x09, 2, 0xa1, 1, 0x85, 1,'
        if raw.count(mouse) != 1:
            raise SystemExit("通常入力の最上位用途を特定できません")
        raw = raw.replace(mouse, mouse.replace(b'0x09, 2,', b'0x09, 1,'))
        return raw.replace(b'"HID_1"',b'"HID_2"')
    if compat and name=='prj.conf':
        return raw + b'\n' + (HERE/'nt_compat.conf').read_bytes()

    if name == 'main.conf':
        lines = raw.splitlines(keepends=True)
        return (HERE/'nt_usb.conf').read_bytes() + b''.join(lines[3 if compat else 1:])
    if name == 'CMakeLists.txt':
        if compat:
            raw += f'\ntarget_compile_definitions(app PRIVATE NT_COMPAT=1 NT_FINGERS={fingers})\n'.encode()
        return raw + b'\nif(NAPE_MAIN)\n  target_sources(app PRIVATE src/nt_touch.c src/nt_packet.c src/nt_usb.c)\nendif()\n'
    if name == 'src/main.c':
        insert = {21: '#include "nt_usb.h"', 166: '  (void)nt_usb_init();'}
        if compat:
            insert[21] += '\n#include "nt_compat.h"'
            insert[128] = """  if (status == USB_DC_DISCONNECTED || status == USB_DC_RESET ||
      status == USB_DC_SUSPEND)
    nt_cancel_exchange();"""
            insert[141] = """_Static_assert(sizeof descriptor == 25, "保守記述子の大きさを確認してください");
static int nt_reconnect(void) { return usb_enable(usb_status); }"""
            insert[242] = """    if (atomic_get(&nt_exchange) == NT_REQUESTED) {
      nape_power_busy(true);
      bool idle = !editor.active && service_idle() && !nape_config_transfer_active() &&
                  !recovery_mode && layout_matches && storage == OWNED;
      int switched = nt_switch_usb(idle, descriptor, &ops, nt_reconnect);
      if (switched == 1)
        recovery_mode = true;
      continue;
    }"""
            insert[166] = '  int touch_rc = nt_usb_init();'
            insert[177] = '''  if (nt_use_control(storage == OWNED, recovery_mode, layout_matches, touch_rc)) {
    usb_hid_register_device(hid, nt_management_descriptor, sizeof(nt_management_descriptor), &nt_control_ops);
  } else {'''
            insert[178] = '  }'
    elif name == 'src/runtime.c':
        # 行番号は固定版とハッシュが一致する場合に限り有効。既存の向き補正後に分岐する。
        insert = {
            17: '#include "nt_touch.h"\n#include "nt_usb.h"\nstatic struct nt_touch nt;\natomic_t nt_last_reason;',
            224: '    if (nt_motion(&nt, e->x, e->y) || (!radio_on && (raw & NT_BUTTON04))) break;',
            255: '  nt_interrupt(&nt);',
            382: '  nt_usb_connected(ready);',
            548: '''      if (seen_epoch != atomic_get(&usb_epoch) || !nt_usb_enabled()) nt_offline(&nt);
      if (radio_on) nt_interrupt(&nt);''',
            582: '''      if (!radio_on || nt.held) edges = nt_edges(&nt, stable, edges,
                       !radio_on && sensor_ok && nape_usb_ready() && nt_usb_enabled());''',
            637: '''    if (nt_usb_enabled()) nt_tick(&nt, k_uptime_get_32(), nt_usb_send);
    else nt_offline(&nt);
    atomic_set(&nt_last_reason, nt.reason);''',
        }
        if compat:
            insert[17] += '\nextern bool nt_compat_running;'
            insert[382] = '  nt_usb_connected(ready && nt_compat_running);'
            if fingers == 4:
                insert[17] += """
#if NT_FINGERS == 4
#include "nt_demo.h"
static struct nt_demo demo;
#endif"""
                insert[637] = """#if NT_FINGERS == 4
    nt_demo_step(&demo, &nt, k_uptime_get_32(), stable, raw,
                 k_uptime_get_32() - last_activity < 150u,
                 running && !radio_on && sensor_ok && nape_usb_ready() && nt_usb_enabled());
#endif
""" + insert[637]
    else:
        return raw
    lines = raw.decode().splitlines(keepends=True)
    for i, block in sorted(insert.items(),reverse=True):
        lines.insert(i,block+'\n')
    return ''.join(lines).encode()

def stage(source, target, compat=False, fingers=3, launcher=False):
    if fingers not in (3,4) or (not compat and fingers != 3):
        raise SystemExit("接点数の指定が不正です")
    root = source.resolve() / 'firmware'
    if target.exists() or target.is_symlink() or root in target.resolve().parents:
        raise SystemExit('新しい別の出力先を指定してください')
    for name, expected in SOURCES.items():
        if hashlib.sha256((root/name).read_bytes()).hexdigest() != expected:
            raise SystemExit('指定版のソースと不一致　'+name)
    files = {}
    for file in root.rglob('*'):
        if file.is_symlink():
            raise SystemExit('リンクは扱えません')
        if file.is_file():
            name=file.relative_to(root).as_posix()
            files[name]=integrate(name,file.read_bytes(),compat,fingers)
    for module in ['touch','packet','usb']:
        for ext,folder in [('c','src'),('h','include')]:
            file='nt_'+module+'.'+ext
            key=folder+'/'+file
            if key in files:
                raise SystemExit('結合済みのファイルがあります')
            files[key]=(HERE/file).read_bytes()
    if compat:
        files['include/nt_compat.h']=(HERE/'nt_compat.h').read_bytes()
        if fingers == 4:
            files['include/nt_demo.h']=(HERE/'nt_demo.h').read_bytes()
    if launcher:
        from stage_launcher import integrate_launcher
        integrate_launcher(files)
    target.mkdir()
    for name,content in files.items():
        path=target/'firmware'/name
        path.parent.mkdir(parents=True,exist_ok=True)
        with path.open('xb') as new:
            new.write(content)
    print('専用基板の作業用ツリーを生成しました。元ソースの変更と機器への送信はありません。')

if __name__=='__main__':
    if len(sys.argv)!=3 and not (len(sys.argv)==4 and sys.argv[3] in ('--compat','--compat-four','--launcher')):
        raise SystemExit('引数に元リポジトリと未作成の出力先を指定してください')
    stage(Path(sys.argv[1]),Path(sys.argv[2]),len(sys.argv)==4,4 if sys.argv[3:] in (['--compat-four'],['--launcher']) else 3,sys.argv[3:]==['--launcher'])
