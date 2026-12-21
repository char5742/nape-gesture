// 設定専用の機器、コレクション、Feature レポートを固定する。
// 同じコレクションにある保守・試験の操作は公開しない。
const FILTER = Object.freeze({vendorId: 0x05ac, productId: 0x0265, usagePage: 0xff00, usage: 11});
const PRODUCT = 'Nape Touch Compatibility Test';
const REPORT = 0xe5;
const LENGTH = 63;
const MAX = 0xffffffff;
const LIMIT_MS = 3000;
const KEYS = ['generation', 'angle', 'reverseX', 'reverseY', 'actions'];
const ACTION = ['kind', 'code', 'mods'];

export function preview() {
  return {
    generation: 0, angle: null, reverseX: false, reverseY: false,
    actions: Array.from({length: 9}, (_, i) => ({kind: i === 3 ? 4 : 0, code: 0, mods: 0})),
  };
}

function integer(value, low, high) {
  return Number.isInteger(value) && value >= low && value <= high;
}

function fields(value, keys) {
  return value !== null && typeof value === 'object' && !Array.isArray(value) &&
    Object.keys(value).length === keys.length && keys.every(k => Object.hasOwn(value, k));
}

export function validate(value) {
  if (!fields(value, KEYS) || !integer(value.generation, 0, MAX)) {
    throw new Error('設定の項目または世代番号が不正です。本体から読み直してください。');
  }
  if (value.angle !== null && !integer(value.angle, 0, 359)) {
    throw new Error('向きは元のまま、または時計回りに0〜359度の整数で指定してください。');
  }
  if (typeof value.reverseX !== 'boolean' || typeof value.reverseY !== 'boolean') {
    throw new Error('方向の反転はオンかオフを選んでください。');
  }
  if (!Array.isArray(value.actions) || value.actions.length !== 9) {
    throw new Error('ボタンとダイヤルの割り当てが9件必要です。');
  }
  for (let i = 0; i < 9; i++) {
    const action = value.actions[i];
    if (!fields(action, ACTION) || !integer(action.kind, 0, 5)) {
      throw new Error(`${i + 1}番目の割り当ての種類が不正です。`);
    }
    const {kind, code, mods} = action;
    if (i >= 7 && (kind === 4 || kind === 5)) {
      throw new Error('ダイヤル回転にはボールとの組み合わせを割り当てられません。');
    }
    const valid = kind === 1 ? integer(code, 1, 12) && mods === 0 :
      kind === 2 ? integer(code, 4, 115) && integer(mods, 0, 255) :
        code === 0 && mods === 0;
    if (!valid) throw new Error(`${i + 1}番目の割り当ての番号または修飾キーが不正です。`);
  }
  return value;
}

function crc32(bytes) {
  let crc = MAX;
  for (let i = 0; i < 59; i++) {
    crc ^= bytes[i];
    for (let bit = 0; bit < 8; bit++) crc = (crc >>> 1) ^ ((crc & 1) ? 0xedb88320 : 0);
  }
  return (~crc) >>> 0;
}

function encode(value, status = 0) {
  validate(value);
  const bytes = new Uint8Array(LENGTH);
  const view = new DataView(bytes.buffer);
  bytes.set([0x4e, 0x47, 0x4c, 0x31, status]);
  view.setUint32(8, value.generation, true);
  bytes[12] = 1;
  bytes[13] = Number(value.reverseX) | (Number(value.reverseY) << 1) | (value.angle === null ? 0 : 4);
  view.setUint16(14, value.angle ?? 0, true);
  for (let i = 0; i < 9; i++) {
    const {kind, code, mods} = value.actions[i];
    bytes.set([kind, code, mods], 16 + i * 4);
  }
  view.setUint32(59, crc32(bytes), true);
  return bytes;
}

function same(a, b) {
  return a.every((byte, i) => byte === b[i]);
}

function decode(report) {
  // WebHID の DataView が元のバッファの一部分でも、表示範囲外を読まない。
  if (!(report instanceof DataView)) throw new Error('本体の応答形式が不正です。');
  let bytes = new Uint8Array(report.buffer, report.byteOffset, report.byteLength);
  if (bytes.length === LENGTH + 1 && bytes[0] === REPORT) bytes = bytes.subarray(1);
  if (bytes.length !== LENGTH) throw new Error('設定レポートの番号または長さが一致しません。');
  const view = new DataView(bytes.buffer, bytes.byteOffset, LENGTH);
  if (crc32(bytes) !== view.getUint32(59, true)) throw new Error('本体の応答が破損しています。');
  const status = bytes[4];
  const flags = bytes[13];
  const value = {
    generation: view.getUint32(8, true),
    angle: flags & 4 ? view.getUint16(14, true) : null,
    reverseX: Boolean(flags & 1),
    reverseY: Boolean(flags & 2),
    actions: Array.from({length: 9}, (_, i) => {
      const pos = 16 + 4 * i;
      return {kind: bytes[pos], code: bytes[pos + 1], mods: bytes[pos + 2]};
    }),
  };
  // 同じ形式に組み直し、識別子、版、未使用ビット、予約領域も全バイト照合する。
  if (!same(bytes, encode(value, status))) throw new Error('本体の設定形式がこの画面に対応していません。');
  switch (status) {
    case 0: return value;
    case 1: return null;
    case 2: throw new Error('本体での保存に失敗しました。');
    case 3: throw new Error('本体を使用中です。操作が終わってから読み直してください。');
    case 4: throw new Error('設定の世代が一致しません。本体から読み直してください。');
    default: throw new Error('本体から不明な状態が返されました。');
  }
}

function matchesCollection(collection) {
  return collection?.usagePage === FILTER.usagePage && collection.usage === FILTER.usage;
}

function matchesDevice(device) {
  return device?.vendorId === FILTER.vendorId && device.productId === FILTER.productId &&
    device.productName === PRODUCT && Array.isArray(device.collections) && device.collections.some(matchesCollection);
}

function checkDevice(device) {
  if (!matchesDevice(device)) throw new Error('対象の Nape Touch テスト機器を選んでください。');
  const collections = device.collections.filter(matchesCollection);
  const features = collections.length === 1 ? collections[0].featureReports : null;
  const reports = Array.isArray(features) ? features.filter(r => r?.reportId === REPORT) : [];
  const items = reports?.length === 1 ? reports[0].items : null;
  if (!Array.isArray(items) || !items.every(item =>
    integer(item?.reportSize, 1, LENGTH * 8) && integer(item.reportCount, 1, LENGTH * 8)) ||
    items.reduce((sum, item) => sum + item.reportSize * item.reportCount, 0) !== LENGTH * 8) {
    throw new Error('この機器のファームウェアは設定レポートに対応していません。');
  }
}

async function bounded(operation, deadline, message) {
  const left = deadline - performance.now();
  const timeout = new Error('本体の応答が時間内に得られませんでした。接続を確認してください。');
  if (left <= 0) throw timeout;
  let timer;
  try {
    const result = await Promise.race([
      new Promise((_, reject) => { timer = setTimeout(() => reject(timeout), left); }),
      operation(),
    ]);
    if (performance.now() > deadline) throw timeout;
    return result;
  } catch (error) {
    if (error === timeout) throw error;
    throw new Error(message);
  } finally {
    clearTimeout(timer);
  }
}

export async function connect() {
  const hid = globalThis.navigator?.hid;
  if (!hid?.requestDevice) throw new Error('WebHIDに対応したブラウザで、安全な接続から開いてください。');
  const selected = await bounded(() => hid.requestDevice({filters: [FILTER]}),
    performance.now() + 60000, '機器を選べませんでした。ブラウザの接続許可を確認してください。');
  // 複合USB機器の別インターフェースが一緒に返る場合がある。開く前に対象だけを選ぶ。
  const candidates = Array.isArray(selected) ? selected.filter(matchesDevice) : [];
  if (candidates.length !== 1) throw new Error('対象の Nape Touch テスト機器を1台選んでください。');
  const [device] = candidates;
  checkDevice(device);
  if (device.opened) throw new Error('この機器はすでに接続されています。');
  let closed = false;
  let busy = false;
  let baseline = null;
  function disconnected(event) {
    if (event.device === device) {
      closed = true;
      baseline = null;
      hid.removeEventListener?.('disconnect', disconnected);
    }
  }
  function ready() {
    if (closed || !device.opened) throw new Error('機器が接続されていません。再接続してください。');
    checkDevice(device);
  }
  async function close() {
    closed = true;
    baseline = null;
    hid.removeEventListener?.('disconnect', disconnected);
    if (device.opened) await bounded(() => device.close(), performance.now() + LIMIT_MS, '機器を閉じられませんでした。');
  }
  hid.addEventListener?.('disconnect', disconnected);
  try {
    await bounded(async () => {
      await device.open();
      if (closed && device.opened) await device.close();
    }, performance.now() + LIMIT_MS, '機器を開けませんでした。USB接続と使用状況を確認してください。');
    ready();
  } catch (error) {
    await close().catch(() => {});
    throw error;
  }

  // 待機中に再試行するのは読み出しだけ。遅れて完了した通信から次の送信を開始しない。
  async function fetchValue(deadline) {
    for (;;) {
      ready();
      const report = await bounded(() => device.receiveFeatureReport(REPORT), deadline,
        '本体から設定を読み出せませんでした。USB接続を確認してください。');
      ready();
      const value = decode(report);
      if (value !== null) return value;
      await new Promise(resolve => setTimeout(resolve, Math.min(50, deadline - performance.now())));
    }
  }

  async function exclusive(operation) {
    if (busy) throw new Error('通信中です。完了までお待ちください。');
    busy = true;
    const previous = baseline;
    baseline = null;
    try {
      ready();
      const result = await operation(previous);
      ready();
      baseline = encode(result);
      return result;
    } finally {
      busy = false;
    }
  }

  return Object.freeze({
    close,
    get connected() { return !closed && Boolean(device.opened); },
    read: () => exclusive(() => fetchValue(performance.now() + LIMIT_MS)),
    save: (original, edited) => exclusive(async previous => {
      // 編集中のオブジェクトが非同期処理中に変更されても、送信予定の値を固定する。
      const before = encode(original);
      const after = encode(edited);
      if (!previous || !same(before, previous) || edited.generation !== original.generation) {
        throw new Error('元の設定を確認できません。本体から読み直してください。');
      }
      const current = await fetchValue(performance.now() + LIMIT_MS);
      if (!same(encode(current), before)) throw new Error('本体の設定が変更されています。読み直してください。');
      if (same(before, after)) return current;
      if (current.generation === MAX) throw new Error('設定の世代番号が上限に達しています。保存できません。');
      const desired = decode(new DataView(after.buffer));
      const request = encode(desired, 0x51);
      const expected = encode({...desired, generation: current.generation + 1});
      ready();
      const deadline = performance.now() + LIMIT_MS;
      try {
        await bounded(() => device.sendFeatureReport(REPORT, request), deadline, '本体への送信を確認できませんでした。');
        const confirmed = await fetchValue(deadline);
        if (!same(encode(confirmed), expected)) throw new Error('保存後の世代番号または設定値が一致しません。');
        return confirmed;
      } catch (error) {
        throw new Error(`${error.message} 自動再送は行いません。本体から読み直してください。`);
      }
    }),
  });
}
