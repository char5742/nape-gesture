"""確認した4接点版に、独立した設定用制御とボタン処理を結合する。"""
from pathlib import Path
from stage_store import integrate_store
HERE=Path(__file__).resolve().parent

def integrate_launcher(files):
    integrate_store(files)
    for name in ('nt_angle.h','nt_angle.c','nt_scroll.h','nt_scroll.c','nt_map.h',
                 'nt_settings.h','nt_settings.c'):
        dest=('include/' if name.endswith('.h') else 'src/')+name
        if dest in files:
            raise SystemExit('既存ファイルと重なります　'+name)
        files[dest]=(HERE/name).read_bytes()
    files['CMakeLists.txt']+=b"""
target_compile_definitions(app PRIVATE NT_LAUNCHER=1)
target_sources(app PRIVATE src/nt_angle.c src/nt_scroll.c src/nt_settings.c)
"""
    def replace(name,old,new):
        key='src/'+name+'.c'
        if files[key].count(old.encode())!=1:
            raise SystemExit('挿入位置を確認できません　'+old)
        files[key]=files[key].replace(old.encode(),new.encode())
    replace('main','    usb_hid_register_device(hid, nt_management_descriptor,',
            '    nt_settings_init();\n    usb_hid_register_device(hid, nt_management_descriptor,')
    replace('main','    if (atomic_get(&nt_exchange) == NT_REQUESTED) {','''    if (nt_settings_pending()) {
      nape_power_busy(true);
      nt_save_input(nt_compat_running && atomic_get(&nt_exchange)==NT_GATE_IDLE &&
                    !editor.active && service_idle() && !nape_config_transfer_active() &&
                    !recovery_mode && layout_matches && storage==OWNED);
      continue;
    }
    if (atomic_get(&nt_exchange) == NT_REQUESTED) {''')
    def rt(old,new):
        replace('runtime',old,new)
    rt('static struct nt_touch nt;', '''#include "nt_map.h"
static struct nt_map mapping;
static struct nt_touch nt;
static uint8_t mouse_refs[8];''')
    rt('    if (nt_motion(&nt, e->x, e->y) || (!radio_on && (raw & NT_BUTTON04))) break;',
       '''    int32_t mx=e->x,my=e->y;
    if (nt_compat_running && !radio_on &&
        nt_map_motion(&mapping,&nt,nape_input_motion_settings(&engine).orientation,&mx,&my)) break;''')
    rt('nape_input_scroll_counts(&engine), e->x, e->y);',
       'nape_input_scroll_counts(&engine), mx, my);')
    rt('  if (code >= 1 && code <= 8) {','''  if (code >= 1 && code <= 8) {
    // 同じマウスボタンの複数割当は最後の解放で閉じる。
    uint8_t *ref=&mouse_refs[code-1];
    if (down) { if ((*ref)++) return; }
    else { if (!*ref || --*ref) return; }''')
    rt('static void clear_input_locked(void) {','''// 設定変更は全ボタンと接点が解放されている間だけ受け付ける。
void nt_save_input(bool allowed) {
  k_mutex_lock(&input_lock, K_FOREVER);
  nt_settings_process(allowed && running && !radio_on && !raw && !stable &&
                      !buttons && !demo.kind && !nt.held && !nt.closing &&
                      !nt_scroll_busy(&mapping.pair) && !mapping.consumed &&
                      nape_usb_ready() && nape_buttons_read()==0);
  nt_settings_copy(&mapping.cfg);
  mapping.angle=(struct nt_angle){0};
  k_mutex_unlock(&input_lock);
}
static void clear_input_locked(void) {
  nt_map_clear(&mapping,action);
  nt_reset(&nt);
  demo=(struct nt_demo){0};
  if (nt_compat_running) nt_settings_copy(&mapping.cfg);''')
    rt('  buttons = 0;', '  memset(mouse_refs,0,sizeof mouse_refs);\n  buttons = 0;')
    rt('      if (seen_epoch != atomic_get(&usb_epoch) || !nt_usb_enabled()) nt_offline(&nt);',
       '''      if (seen_epoch != atomic_get(&usb_epoch)) {
        nt_map_clear(&mapping,action);
        nt_reset(&nt);
        demo=(struct nt_demo){0};
      }''')
    rt('''      if (!radio_on || nt.held) edges = nt_edges(&nt, stable, edges,
                       !radio_on && sensor_ok && nape_usb_ready() && nt_usb_enabled());''',
       '''      if (nt_compat_running && !radio_on) {
        edges=nt_map_buttons(&mapping,&nt,stable,raw,edges,
                             !demo.kind && sensor_ok && nape_usb_ready() && nt_usb_enabled(),action);
      }''')
    rt('        nape_input_wheel(&engine, ring);',
       '''        if (radio_on || !nt_compat_running || !nt_map_ring(&mapping,ring,action))
          nape_input_wheel(&engine, ring);''')
    rt('                 k_uptime_get_32() - last_activity < 150u,',
       '                 k_uptime_get_32() - last_activity < 150u || nt_scroll_busy(&mapping.pair),')
    rt('''    if (nt_usb_enabled()) nt_tick(&nt, k_uptime_get_32(), nt_usb_send);
    else nt_offline(&nt);''',
       '''    if (nt_usb_enabled()) {
      if (nt_scroll_busy(&mapping.pair))
        nt_scroll_tick(&mapping.pair,k_uptime_get_32(),nt_usb_send);
      else nt_tick(&nt,k_uptime_get_32(),nt_usb_send);
    } else {
      nt_offline(&nt);
      nt_scroll_reset(&mapping.pair);
    }''')
