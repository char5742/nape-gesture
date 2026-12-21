// node --test Launcher/test-transport.mjs で実行。USB 機器にもネットワークにも接続しない。
import {test, after} from 'node:test';
import assert from 'node:assert/strict';
import {crc32} from 'node:zlib';
import {execFileSync} from 'node:child_process';
import {existsSync, mkdtempSync, rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {fileURLToPath} from 'node:url';
import {connect, preview, validate} from './transport.mjs';

const originalNavigator = Object.getOwnPropertyDescriptor(globalThis, 'navigator');
function setHid(hid) {
  Object.defineProperty(globalThis, 'navigator', {configurable: true, value: {hid}});
}
after(() => {
  if (originalNavigator) Object.defineProperty(globalThis, 'navigator', originalNavigator);
  else delete globalThis.navigator;
});

// テスト入力のバイト配列は本体の形式で独立して作る。検査値も本番とは別の実装で計算する。
const sample = '4e474c3100000000000000000100000000000000000000000000000004000000000000000000000000000000000000000000000000000000000000e863aa44';
const expectedSet = '4e474c31510000000102030401076701010c00000273ff000300000004000000050000000000000001010000020401000300000000000000000000cabf749f';
const id = 0xe5;
const generation = 0x04030201;
const filter = {vendorId: 0x05ac, productId: 0x0265, usagePage: 0xff00, usage: 11};

function asView(bytes, prefix = null) {
  const packet = Buffer.concat([Buffer.alloc(5, 0x7e), prefix === null ? Buffer.alloc(0) : Buffer.from([prefix]),
    bytes, Buffer.alloc(7, 0xef)]);
  return new DataView(packet.buffer, packet.byteOffset + 5, packet.length - 12);
}
function get({number = 0, status = 0, prefix = null, adjust, template = sample} = {}) {
  const b = Buffer.from(template, 'hex');
  b[4] = status;
  b.writeUInt32LE(number, 8);
  adjust?.(b);
  b.writeUInt32LE(crc32(b.subarray(0, 59)), 59);
  return asView(b, prefix);
}
function mock() {
  const report = {reportId: id, items: [{reportSize: 8, reportCount: 63}]};
  const collection = {usagePage: filter.usagePage, usage: filter.usage, featureReports: [
    {reportId: 0xf2}, {reportId: 0xf3}, report,
  ]};
  const writes = [], reads = [], filters = [], replies = [];
  let opens = 0, closes = 0;
  const device = {
    vendorId: filter.vendorId, productId: filter.productId, productName: 'Nape Touch Compatibility Test',
    collections: [collection], opened: false,
    async open() { opens++; this.opened = true; },
    async close() { closes++; this.opened = false; },
    async receiveFeatureReport(reportId) {
      reads.push(reportId);
      const reply = replies.shift();
      if (typeof reply === 'function') return reply();
      if (!reply) throw new Error('模擬応答なし');
      return reply;
    },
    async sendFeatureReport(reportId, data) {
      writes.push({id: reportId, hex: Buffer.from(data).toString('hex')});
    },
  };
  const hid = new EventTarget();
  hid.requestDevice = async options => { filters.push(options); return [device]; };
  setHid(hid);
  function unplug(target = device) {
    hid.dispatchEvent(Object.assign(new Event('disconnect'), {device: target}));
  }
  return {hid, device, collection, report, replies, reads, writes, filters, unplug,
    get opens() { return opens; }, get closes() { return closes; }};
}

test('見本は呼び出しごとに独立し、04だけが4本指とボールの組み合わせ', () => {
  const value = preview();
  assert.deepEqual(value.actions.map(a => a.kind), [0, 0, 0, 4, 0, 0, 0, 0, 0]);
  value.actions[0].code = 5;
  assert.equal(value.actions[1].code, 0);
  assert.equal(preview().actions[0].code, 0);
});

test('世代・角度・反転・各コードの境界とダイヤルの制限を確認', () => {
  for (const fields of [{generation: 0xffffffff}, {angle: 0}, {angle: 359}, {angle: null}]) {
    validate({...preview(), ...fields});
  }
  for (const fields of [{generation: -1}, {generation: 2 ** 32}, {generation: '1'}, {angle: -1},
    {angle: 360}, {angle: 3.1}, {angle: NaN}, {reverseX: 1}, {reverseY: null}, {actions: []},
    {actions: Array(9)}, {actions: [...preview().actions, 1]}, {unexpected: true}]) {
    assert.throws(() => validate({...preview(), ...fields}));
  }
  for (const [kind, code, mods, slot = 0] of [[1, 0, 0], [1, 13, 0], [1, 1, 1], [2, 3, 0],
    [2, 116, 0], [2, 4, -1], [2, 4, 256], [2, 4, 0.5], [0, 1, 0], [3, 0, 1], [4, 0, 1],
    [5, 1, 0], [6, 0, 0], [4, 0, 0, 7], [5, 0, 0, 8]]) {
    const value = preview();
    value.actions[slot] = {kind, code, mods};
    assert.throws(() => validate(value));
  }
});

test('未対応ブラウザ、選択取消、対象なし、権限拒否を日本語で報告', async () => {
  setHid(undefined);
  await assert.rejects(connect(), /WebHID/);
  for (const requestDevice of [async () => [], async () => [{}, {}], async () => { throw new Error('denied'); }]) {
    setHid({requestDevice});
    await assert.rejects(connect(), /機器/);
  }
  const m = mock();
  m.device.open = async () => { throw new Error('denied'); };
  await assert.rejects(connect(), /開けません/);
  assert.equal(m.writes.length, 0);
});

test('複合機器の中で対象だけを開く。設定用の対象が複数ならどれも開かない', async () => {
  const mouse = mock();
  mouse.collection.usagePage = 1;
  mouse.collection.usage = 2;
  const another = mock();
  another.device.productName = '別製品';
  const m = mock();
  m.hid.requestDevice = async () => [mouse.device, m.device, another.device];
  const link = await connect();
  assert.equal(link.connected, true);
  m.replies.push(get());
  assert.deepEqual(await link.read(), preview());
  m.unplug(mouse.device);
  assert.equal(link.connected, true);
  m.unplug();
  assert.equal(link.connected, false);
  await link.close();
  assert.equal(m.opens, 1);
  for (const inactive of [mouse, another]) {
    assert.equal(inactive.opens, 0);
    assert.equal(inactive.closes, 0);
    assert.deepEqual(inactive.reads, []);
    assert.deepEqual(inactive.writes, []);
  }
  const second = mock();
  second.hid.requestDevice = async () => [mouse.device, m.device, second.device];
  await assert.rejects(connect(), /1台/);
  assert.equal(second.opens, 0);
  assert.equal(m.opens, 1);
  assert.equal(mouse.opens, 0);
});

test('別機器・旧ファーム・保守のみ・設定レポートの長さ違いは開かず書かない', async () => {
  for (const mutate of [m => m.device.vendorId++, m => m.device.productId++, m => m.device.productName = 'Nape',
    m => m.collection.usagePage++, m => m.collection.usage++, m => m.collection.featureReports.pop(),
    m => m.collection.featureReports.push(m.report), m => m.report.items[0].reportCount++,
    m => m.report.items = [], m => m.device.collections.push(m.collection)]) {
    const m = mock();
    mutate(m);
    await assert.rejects(connect(), /対象|対応/);
    assert.equal(m.opens, 0);
    assert.deepEqual(m.reads, []);
    assert.deepEqual(m.writes, []);
  }
});

test('IDの有無とバッファ内の位置を処理し、全9件の設定をE5へ1回だけ送って読戻す', async () => {
  const m = mock();
  const link = await connect();
  assert.deepEqual(m.filters, [{filters: [filter]}]);
  m.replies.push(get({number: generation}), get({number: generation, prefix: id}),
    get({number: generation, status: 1}), get({number: generation + 1, template: expectedSet, prefix: id}));
  const base = await link.read();
  assert.deepEqual(base, {...preview(), generation});
  const edited = {...base, reverseX: true, reverseY: true, angle: 359,
    actions: [[1, 12, 0], [2, 115, 255], [3, 0, 0], [4, 0, 0], [5, 0, 0], [0, 0, 0],
      [1, 1, 0], [2, 4, 1], [3, 0, 0]].map(([kind, code, mods]) => ({kind, code, mods}))};
  const pending = link.save(base, edited);
  edited.angle = 13;
  const result = await pending;
  assert.deepEqual(result, {...edited, angle: 359, generation: generation + 1});
  assert.deepEqual(m.reads, [id, id, id, id]);
  assert.deepEqual(m.writes, [{id, hex: expectedSet}]);
  await link.close();
  assert.equal(m.closes, 1);
  await assert.rejects(link.read(), /接続/);
});

test('長さ、先頭ID、検査値、識別子、版、角度、予約ビットと予約領域をすべて検査', async () => {
  const m = mock();
  const link = await connect();
  const badCrc = Buffer.from(sample, 'hex');
  badCrc[60] ^= 1;
  const cases = [asView(badCrc), asView(Buffer.alloc(62)), asView(Buffer.alloc(65)), get({prefix: 0xf2}),
    get({adjust: b => {b[13] = 4; b.writeUInt16LE(360, 14);}})];
  for (const index of [0, 1, 2, 3, 5, 6, 7, 12, 13, 14, 15, 19, 23, 27, 31, 35, 39, 43, 47, 51,
    52, 53, 54, 55, 56, 57, 58]) {
    cases.push(get({adjust: b => { b[index] ^= 0x80; }}));
  }
  for (const report of cases) {
    m.replies.push(report);
    await assert.rejects(link.read(), /本体|レポート|向き/);
  }
  assert.deepEqual(m.writes, []);
  await link.close();
});

test('保存直前の世代競合、同世代での値競合、元値の改変、上限では送信しない', async () => {
  for (const conflict of [get({number: 1}), get({adjust: b => { b[13] = 1; }})]) {
    const m = mock();
    const link = await connect();
    m.replies.push(get(), conflict);
    const base = await link.read();
    await assert.rejects(link.save(base, {...base, angle: 0}), /変更/);
    assert.deepEqual(m.writes, []);
    await link.close();
  }
  const m = mock();
  const link = await connect();
  const max = () => get({number: 0xffffffff});
  m.replies.push(max(), max(), max(), get());
  const base = await link.read();
  assert.deepEqual(await link.save(base, base), base);
  await assert.rejects(link.save(base, {...base, reverseX: true}), /上限/);
  const changed = await link.read();
  changed.reverseX = true;
  await assert.rejects(link.save(changed, preview()), /元の設定/);
  assert.deepEqual(m.writes, []);
  await link.close();
});

test('読戻しで失敗・使用中・不一致・未知状態・誤った世代や値・応答喪失を成功としない', async () => {
  for (const reply of [get({status: 2}), get({status: 3}), get({status: 4}), get({status: 5}),
    get({number: 1}), get({number: 2, adjust: b => { b[13] = 4; }}), get(), () => { throw new Error(); }]) {
    const m = mock();
    const link = await connect();
    m.replies.push(get(), get(), reply);
    const base = await link.read();
    const edited = {...base, angle: 0};
    await assert.rejects(link.save(base, edited), /再送/);
    await assert.rejects(link.save(base, edited), /読み直し/);
    assert.equal(m.writes.length, 1);
    assert.equal(Buffer.from(m.writes[0].hex, 'hex')[13], 4);
    await link.close();
  }
});

test('通信の重複を拒否し、送信失敗時は再送しない', async () => {
  const m = mock();
  const link = await connect();
  m.replies.push(get(), get());
  const base = await link.read();
  const edited = {...base, reverseY: true};
  const send = m.device.sendFeatureReport;
  m.device.sendFeatureReport = async (...args) => { await send(...args); throw new Error('failed'); };
  const saving = link.save(base, edited);
  await assert.rejects(link.save(base, edited), /通信中/);
  await assert.rejects(link.read(), /通信中/);
  await assert.rejects(saving, /送信/);
  assert.equal(m.writes.length, 1);
  await link.close();
});

test('保存直前の再照合中に抜線または機器情報変更が起きても書き込まない', async () => {
  for (const change of [m => m.unplug(), m => m.device.productId++, m => m.collection.featureReports.pop()]) {
    const m = mock();
    const link = await connect();
    m.unplug({});
    m.replies.push(get(), () => { change(m); return get(); });
    const base = await link.read();
    await assert.rejects(link.save(base, {...base, angle: 90}), /接続|対象|対応/);
    assert.deepEqual(m.writes, []);
    await link.close();
  }
});

test('3秒の上限を実時間で確認し、遅延した照合結果で送信しない', async () => {
  const m = mock();
  const link = await connect();
  let finish;
  const delayed = new Promise(resolve => { finish = resolve; });
  m.replies.push(get(), delayed);
  const base = await link.read();
  const start = performance.now();
  const stale = assert.rejects(link.save(base, {...base, reverseX: true}), /時間内/);
  const busy = mock();
  const link2 = await connect();
  busy.replies.push(get(), get(), ...Array(100).fill(get({status: 1})));
  const base2 = await link2.read();
  await Promise.all([stale, assert.rejects(link2.save(base2, {...base2, angle: 1}), /時間内/)]);
  const elapsed = performance.now() - start;
  assert.ok(elapsed >= 2950 && elapsed < 4000);
  finish(get());
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(m.writes.length, 0);
  assert.equal(busy.writes.length, 1);
  await Promise.all([link.close(), link2.close()]);
});

// リポジトリ内で実行する場合は実際のファームウェアのパーサと照合する。
// 一時実行ファイルはUSBにアクセスせず、模擬記憶領域への保存後に都度初期化する。
const firmware = fileURLToPath(new URL('../Firmware/NapeTouch/', import.meta.url));
const parser = join(firmware, 'nt_settings.c');
test('本体のC実装と設定を60世代にわたり相互照合', {
  skip: !existsSync(parser) && '同梱のファームウェアソースが必要です',
}, async t => {
  const dir = mkdtempSync(join(tmpdir(), 'nape-e5-'));
  t.after(() => rmSync(dir, {recursive: true, force: true}));
  const exe = join(dir, 'settings');
  execFileSync('cc', ['-x', 'c', '-std=c11', '-Wall', '-Wextra', '-Werror', '-DNT_USB_HOST_TEST',
    '-I', firmware, '-o', exe, '-', parser], {input: `
    #include "nt_settings.h"
    #include "nt_store.h"
    #include <stdio.h>
    #include <string.h>
    static uint8_t storage[40];
    static uint32_t generation;
    bool nt_store_load(uint8_t out[40], uint32_t *g) {
      if (generation) memcpy(out, storage, 40);
      *g = generation;
      return true;
    }
    bool nt_store_save(const uint8_t data[40], uint32_t expected) {
      if (expected != generation || expected >= 60) return false;
      memcpy(storage, data, 40);
      generation++;
      return true;
    }
    int main(void) {
      uint8_t request[64], reply[64];
      nt_settings_init();
      if (nt_settings_get(reply)) return 1;
      while (fread(request, 1, 64, stdin) == 64) {
        if (nt_settings_put(request)) return 2;
        nt_settings_process(true);
        nt_settings_init();
        if (nt_settings_get(reply)) return 3;
      }
      return fwrite(reply, 1, 64, stdout) == 64 ? 0 : 4;
    }
  `});
  const m = mock();
  m.device.receiveFeatureReport = async reportId => {
    assert.equal(reportId, id);
    const input = Buffer.concat(m.writes.map(w => Buffer.concat([Buffer.from([w.id]), Buffer.from(w.hex, 'hex')])));
    return asView(execFileSync(exe, [], {input}));
  };
  const link = await connect();
  let current = await link.read();
  assert.deepEqual(current, preview());
  for (let i = 0; i < 60; i++) {
    const edited = {...current, angle: [0, 359, 180, null, 90, 91][i % 6], reverseX: i % 2 === 0, reverseY: i % 3 === 0,
      actions: Array.from({length: 9}, (_, slot) => {
        const kind = (i + slot) % (slot >= 7 ? 4 : 6);
        const code = kind === 1 ? 1 + i % 12 : kind === 2 ? 4 + (i * 7 + slot) % 112 : 0;
        return {kind, code, mods: kind === 2 ? (i * 17 + slot) % 256 : 0};
      })};
    current = await link.save(current, edited);
    assert.deepEqual(current, {...edited, generation: i + 1});
    assert.equal(m.writes.length, i + 1);
  }
  await link.close();
});
