import {connect, preview, validate} from './transport.mjs';

const $ = id => document.getElementById(id);
const names = ['01','02','03','04','M1','M2','小丸','ダイヤル左','ダイヤル右'];
const options = ['元の割り当て','マウス操作','ショートカット','無効','4指 ＋ ボール','2指 ＋ ボール'];
const mouseNames = ['','左クリック','右クリック','中央クリック','戻る','進む','ボタン6','ボタン7','ボタン8','上にスクロール','下にスクロール','左にスクロール','右にスクロール'];
const hints = [
  '元のボタン設定をそのまま使います。',
  '割り当てるマウス操作を選択してください。',
  '修飾キーは複数選べます。記号はキーボード配列で異なります。',
  'この操作では入力を送信しません。',
  'ボタンを押しながらボールを転がして、4本指のスワイプを送ります。',
  'ボタンを押しながらボールを転がして、縦横や斜めにスクロールします。'
];
const modifiers = ['Ctrl','Shift','Option','⌘ Cmd','右Ctrl','右Shift','右Option','右⌘'];
const keyNames = new Map();
const limit = 0xffffffff;
let link = null, original = preview(), draft = structuredClone(original);
let selected = 3, busy = false, failed = false, reviewed = null, manualAngle = false, fromDevice = false;
const svgNS = 'http://www.w3.org/2000/svg';
const item = (tag,text) => { const el = document.createElement(tag); el.textContent = text; return el; };
function button(title, onClick, parent) {
  const b = item('button', title);
  b.type = 'button';
  b.addEventListener('click', onClick);
  parent.append(b);
  return b;
}
function keys(group, first, labels) {
  const list = document.createElement('optgroup');
  list.label = group;
  labels.forEach((name,i) => {
    keyNames.set(i+first,name);
    list.append(new Option(name, i+first));
  });
  $('key').append(list);
}
const series = (n, f) => Array.from({length:n},(_,i)=>f(i));
keys('英字',4,[...'ABCDEFGHIJKLMNOPQRSTUVWXYZ']);
keys('数字',30,[...'1234567890']);
keys('文字入力・記号',40,['Return','Esc','Backspace','Tab','スペース','−','＝','[',']','＼','非US #','；','引用符','バッククォート','，','．','／','Caps Lock']);
keys('ファンクション',58,series(12,i=>'F'+(i+1)));
keys('編集・移動',70,['Print Screen','Scroll Lock','Pause','Insert','Home','Page Up','Delete','End','Page Down','→ 右','← 左','↓ 下','↑ 上']);
keys('テンキー',83,['Num Lock','テンキー ÷','テンキー ×','テンキー −','テンキー ＋','テンキー Enter',...[...'1234567890'].map(x=>'テンキー '+x),'テンキー .']);
keys('その他',100,['非US ＼','アプリケーション','電源','テンキー ＝']);
keys('拡張ファンクション',104,series(12,i=>'F'+(i+13)));
mouseNames.slice(1).forEach((name,i)=>$('mouse').append(new Option(name,i+1)));

function label(a) {
  if (a.kind === 1) return mouseNames[a.code];
  if (a.kind === 2) return [...modifiers.filter((_,i)=>a.mods & (1<<i)),keyNames.get(a.code)].join(' + ');
  return options[a.kind];
}
const placement = angle => angle === null ? '元の向き' : angle+'°';
const flip = value => value ? '反転' : '通常';
function changes(a,b) {
  const list = [];
  function add(name,from,to) { if (from !== to) list.push([name,from,to]); }
  names.forEach((n,i) => add(n,label(a.actions[i]),label(b.actions[i])));
  add('設置角度', placement(a.angle),placement(b.angle));
  add('スクロール左右',flip(a.reverseX),flip(b.reverseX));
  add('スクロール上下',flip(a.reverseY),flip(b.reverseY));
  return list;
}
function pick(i) { selected = i; render(); }
const points = [[264,81],[264,199],[736,81],[736,199],[97,81],[97,199],[864,222],[404,140],[596,140]];
const controls = names.map((name,i) => {
  const g = document.createElementNS(svgNS,'g');
  g.setAttribute('tabindex','0');
  g.setAttribute('role','button');
  g.dataset.part = i;
  const use = document.createElementNS(svgNS,'use');
  use.setAttribute('href','./device.svg#k'+i);
  g.append(use);
  const [x,y] = points[i];
  if (i===6) {
    const target = document.createElementNS(svgNS,'circle');
    target.setAttribute('cx',x);
    target.setAttribute('cy',y);
    target.setAttribute('r',40);
    target.setAttribute('fill','transparent');
    g.append(target);
  } else if (i>=7) {
    // 矢印を周囲ごと押せるようにし、リング本体も選択範囲に残す。
    const pad=document.createElementNS(svgNS,'circle');
    pad.setAttribute('class','dial-pad');
    pad.setAttribute('cx',x);
    pad.setAttribute('cy',y);
    pad.setAttribute('r',43);
    const arrow=document.createElementNS(svgNS,'path');
    arrow.setAttribute('class','turn');
    arrow.setAttribute('transform','translate('+x+' '+y+') scale('+(i===7?-1:1)+' 1)');
    arrow.setAttribute('d','M15 14A21 21 0 1 1 20 -6M20 -22V-5H3');
    g.append(pad,arrow);
  } else {
    const t = document.createElementNS(svgNS,'text');
    t.setAttribute('x',x);
    t.setAttribute('y',y);
    t.textContent = name;
    g.append(t);
  }
  g.addEventListener('click',()=>pick(i));
  g.addEventListener('keydown',e=>{
    if (['Enter',' '].includes(e.key)) {e.preventDefault(); pick(i);}
  });
  $('device').append(g);
  const b = button('',()=>pick(i),$('parts'));
  b.append(item('strong',i===7?'↶ 左回し':i===8?'↷ 右回し':name),item('span',''));
  return {g,b};
});
const choices = new Map();
for (const kind of [4,5,0,1,2,3]) {
  const b = button('',()=>{
    if (draft.actions[selected].kind === kind) return;
    draft.actions[selected] = {kind,code:kind===1?1:kind===2?4:0,mods:0};
    render();
  },kind>=4?$('gestures'):$('actions'));
  b.dataset.kind=kind;
  b.append(item('span',options[kind]));
  choices.set(kind,b);
}
const modButtons = modifiers.map((name,i)=>button(name,()=>{
  draft.actions[selected].mods ^= 1<<i;
  render();
},$('mods')));
for (const id of ['mouse','key']) $(id).onchange = () => {
  draft.actions[selected].code = Number($(id).value);
  render();
};
const presetAngles = [null,0,90,180,270];
const angleButtons = presetAngles.map((n,i) => {
  const b = button(placement(n),()=>{draft.angle=n; render();},$('presets'));
  if (i) b.title = '小丸が'+['','上','右','下','左'][i]+'側';
  return b;
});
$('angle').oninput = () => { draft.angle = Number($('angle').value); render(); };
$('degrees').oninput = () => {
  const field = $('degrees');
  if (!field.validity.valid || !Number.isInteger(field.valueAsNumber)) {
    field.setAttribute('aria-invalid','true');
    $('angleHint').textContent='0〜359の整数を入力してください。';
    $('review').disabled=true;
    return;
  }
  draft.angle = field.valueAsNumber;
  manualAngle = true;
  render();
  manualAngle = false;
};
$('degrees').onblur = () => render();
for (const id of ['reverseX','reverseY']) $(id).onchange = () => {
  draft[id]=$(id).checked;
  render();
};
const press=(el,yes)=>el.setAttribute('aria-pressed',String(yes));
function render() {
  const active = Boolean(link), atLimit = active && original.generation >= limit;
  const n = changes(original,draft).length;
  $('badge').textContent = failed ? (fromDevice?'前回の設定':'見本') : fromDevice ? '実機接続中' : '見本';
  $('badge').className = failed ? 'warn' : active ? 'online' : '';
  $('sample').hidden = !active && !failed;
  $('reload').hidden = !active;
  $('connect').querySelector('span').textContent = active ? '接続解除' : 'USBで接続';
  $('count').textContent = (fromDevice?'':'見本 · ') + (n ? n+'件の変更' : '変更なし');
  $('review').disabled = busy || !n || failed || atLimit;
  $('undo').disabled = busy || !n;
  $('assignment').disabled = busy || failed || atLimit;
  $('chosen').textContent = names[selected];
  const action = draft.actions[selected];
  controls.forEach(({g,b},i)=>{
    const value = label(draft.actions[i]);
    b.lastChild.textContent = value;
    b.title=names[i]+'　'+value;
    b.classList.toggle('changed',value!==label(original.actions[i]));
    g.setAttribute('aria-label',b.title);
    press(g,i===selected);
    press(b,i===selected);
  });
  for (const [kind,b] of choices) {
    b.disabled=selected>6 && kind>=4;
    press(b,kind===action.kind);
  }
  $('hint').textContent=selected>6 && action.kind===0 ? 'ダイヤルには通常の操作を割り当てられます。' : hints[action.kind];
  $('mousePanel').hidden=action.kind!==1;
  $('keyPanel').hidden=action.kind!==2;
  if (action.kind===1) $('mouse').value=action.code;
  if (action.kind===2) {
    $('key').value=action.code;
    modButtons.forEach((b,i)=>press(b,Boolean(action.mods & (1<<i))));
    $('chord').textContent=label(action);
  }
  const angle=draft.angle;
  angleButtons.forEach((b,i)=>press(b,presetAngles[i]===angle));
  $('degrees').removeAttribute('aria-invalid');
  if (!manualAngle) $('degrees').value=angle??'';
  $('angle').value=angle??90;
  $('angle').setAttribute('aria-valuetext',placement(angle));
  $('rotating').style.transform='rotate('+((angle??90)-90)+'deg)';
  $('rotating').hidden=angle===null;
  $('heading').textContent=placement(angle);
  $('angleHint').textContent=angle===null?'本体の向きを維持します。現在の角度は未取得です。':'小丸が上の向きが0°、右が90°です。向き補正は1回だけ適用します。';
  for (const id of ['reverseX','reverseY']) $(id).checked=draft[id];
  for (const b of document.querySelectorAll('.tools button')) b.disabled=busy;
  for (const el of document.querySelectorAll('.angles input,.angles button,.scroll input')) el.disabled=busy || failed || atLimit;
  $('status').textContent = busy ? '機器と通信中です…' : failed ? '確認が必要です。書き込みを停止しました。' : active ?
    '設定の世代 '+original.generation+(atLimit?'　保存上限に達しました。':'') : '見本で設定を試せます。機器には書き込みません。';
}
function reset(value) {
  validate(value);
  fromDevice=Boolean(link);
  original=structuredClone(value);
  draft=structuredClone(value);
  failed=false;
  $('error').hidden=true;
  render();
}
const canReplace=()=>!changes(original,draft).length || window.confirm('編集中の変更を破棄しますか？');
// 通信層が対象機器の接続状態を更新した後に確認する。ほかの機器の着脱は無視する。
globalThis.navigator?.hid?.addEventListener?.('disconnect',()=>queueMicrotask(()=>{
  if (!link || link.connected !== false) return;
  link=null;
  failed=true;
  if ($('diff').open) $('diff').close();
  $('error').textContent='USB接続が切れました。再接続して本体の設定を読み直してください。';
  $('error').hidden=false;
  render();
}));
async function closeLink() {
  const old=link;
  link=null;
  if (old) await old.close();
}
async function request(fn) {
  if (busy) return;
  busy=true;
  render();
  try {
    await fn();
  } catch (err) {
    failed=true;
    $('error').textContent=(err?.message || '接続に失敗しました。') + (link?'　再読み込みして本体の状態を確認してください。':'　対応する機器を接続し直すか、見本を試してください。');
    $('error').hidden=false;
  } finally {
    busy=false;
    render();
  }
}
$('connect').onclick=()=>{
  if (!canReplace()) return;
  if (link) return request(async()=>{await closeLink();reset(preview());});
  request(async()=>{
    link=await connect();
    reset(await link.read());
  });
};
$('sample').onclick=()=>{
  if (canReplace()) request(async()=>{await closeLink();reset(preview());});
};
$('reload').onclick=()=>{
  if (link && canReplace()) request(async()=>reset(await link.read()));
};
$('undo').onclick=()=>{draft=structuredClone(original);render();};
$('review').onclick=()=>{
  const delta=changes(original,draft);
  if (!delta.length || failed || busy || (link && original.generation>=limit)) return;
  try {validate(draft);} catch(err) { $('error').textContent=err.message;$('error').hidden=false;return; }
  reviewed=structuredClone(draft);
  $('rows').replaceChildren();
  for (const [name,before,after] of delta) {
    const row=item('div','');
    row.append(item('b',name),item('span',before),item('small','→'),item('strong',after));
    $('rows').append(row);
  }
  $('diffTitle').textContent=link?'本体への書き込みを確認':'見本の変更を確認';
  $('diffHint').textContent=link?'書き込み後に本体から読み直して照合します。':'プレビューのため本体への書き込みはできません。';
  $('save').hidden=!link;
  $('save').disabled=!link;
  $('diff').showModal();
};
$('cancel').onclick=()=>$('diff').close();
$('diff').onclose=()=>{reviewed=null;};
$('save').onclick=async()=>{
  if (!link || busy || failed || !reviewed || !$('diff').open || original.generation>=limit || !changes(original,reviewed).length || changes(draft,reviewed).length) return;
  const value=structuredClone(reviewed);
  $('save').disabled=true;
  $('diff').close();
  await request(async()=>{
    validate(value);
    const saved=await link.save(structuredClone(original),value);
    validate(saved);
    if (changes(saved,value).length || saved.generation!==original.generation+1) throw new Error('本体の読み戻し結果が一致しません。');
    reset(saved);
  });
  if (!failed) $('status').textContent='書き込み・照合完了　設定の世代 '+original.generation;
};
reset(original);
