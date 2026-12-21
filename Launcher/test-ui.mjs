// node --test Launcher/test-ui.mjs で実行。DOMと機器を模擬し、通信と実画面操作を行わない。
// 実ブラウザでの描画、実機の保存や再起動後の状態は別途確認する。
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {crc32} from 'node:zlib';

class Element {
  constructor() {
    this.classList = {toggle() {}};
    this.dataset = {};
    this.style = {};
    this.list = [];
    this.handlers = {};
    this.attrs = {};
    this.validity = {valid:true};
  }
  get valueAsNumber() { return Number(this.value); }
  addEventListener(k,fn) { this.handlers[k]=fn; }
  append(...ns) { this.list.push(...ns); this.lastChild=ns.at(-1); }
  removeAttribute(a) { delete this.attrs[a]; }
  setAttribute(a,b) { this.attrs[a]=b; }
  querySelector() { return this.lastChild; }
  click() { if (!this.disabled) return (this.onclick||this.handlers.click)?.(); }
  replaceChildren() { this.list=[]; }
  showModal() { this.open=true; }
  close() { this.open=false; this.onclose?.(); }
}

const html=readFileSync(new URL('index.html',import.meta.url),'utf8');
const nodes=new Map(Array.from(html.matchAll(/id="([^"]+)"/g),m=>[m[1],new Element()]));
const el=name=>{assert(nodes.has(name),name);return nodes.get(name);};
el('connect').append(new Element());
globalThis.window={confirm:()=>true};
globalThis.document={
  getElementById:el, createElement:()=>new Element(), createElementNS:()=>new Element(),
  querySelectorAll:()=>[]
};
globalThis.Option=class {constructor(name,value){this.name=name;this.value=value;}};

let raw=Buffer.alloc(63),writes=0,fail=false;
raw.write('NGL1'); raw[12]=1; raw[28]=4;
function checksum() { raw.writeUInt32LE(crc32(raw.subarray(0,59)),59); }
checksum();
const device={
  collections:[{usagePage:0xff00,usage:11,featureReports:[{reportId:229,items:[{reportSize:8,reportCount:63}]}]}],
  vendorId:0x05ac,productId:0x0265,productName:'Nape Touch Compatibility Test',opened:false,
  async open(){this.opened=true;},
  async close(){this.opened=false;},
  async receiveFeatureReport(){return new DataView(raw.buffer,raw.byteOffset,raw.length);},
  async sendFeatureReport(id,data) {
    writes++;
    assert.equal(id,229);
    if(fail) throw Error('模擬書き込み失敗');
    raw=Buffer.from(data);
    raw[4]=0;
    raw.writeUInt32LE(raw.readUInt32LE(8)+1,8);
    checksum();
  }
};
const hid=new EventTarget();
hid.requestDevice=async()=>[device];
Object.defineProperty(globalThis,'navigator',{value:{hid}});
await import('./app.mjs');
const wait=()=>new Promise(resolve=>setImmediate(resolve));

assert.match(html, /<header>[\s\S]+設定対応ファーム導入済みの有線Nape Pro用[\s\S]+Chrome \/ Edge[\s\S]+aria-describedby="compatibility"[\s\S]+<\/header>/);
assert.match(html, /スクロールの反転<\/h2><small>2指のみ<\/small>/);
assert.equal(el('parts').list.length,9);
for (const i of [7,8]) {
  const [,pad,arrow]=el('device').list[i].list;
  assert.equal(pad.attrs.class,'dial-pad');
  assert(Number(pad.attrs.r)>=42);
  assert.equal(arrow.attrs.class,'turn');
  assert(arrow.attrs.transform.endsWith(i===7?'scale(-1 1)':'scale(1 1)'));
}
assert.equal(el('key').list.flatMap(x=>x.list).length,112);
for (let i=0;i<9;i++) {
  el('device').list[i].click();
  assert.equal(el('parts').list[i].attrs['aria-pressed'],'true');
  assert.equal(el('gestures').list[0].disabled,i>=7);
}
el('actions').list[1].click();
el('review').click();
assert.equal(el('save').hidden,true);
assert.equal(writes,0);
el('cancel').click();
el('connect').click();
await wait();
assert.equal(el('badge').textContent,'実機接続中',el('error').textContent);
assert.equal(writes,0);
el('parts').list[3].click();
el('actions').list[2].click();
el('mods').list[3].click();
el('key').value='26';
el('key').onchange();
for (const [i,angle] of [0,90,180,270].entries()) {
  el('presets').list[i+1].click();
  assert.equal(el('rotating').style.transform,'rotate('+(angle-90)+'deg)');
}
el('presets').list[0].click();
assert.equal(el('rotating').hidden,true);
el('degrees').value=307;
el('degrees').oninput();
el('reverseX').checked=true;
el('reverseX').onchange();
el('review').click();
assert.equal(el('rows').list.length,3);
assert.equal(writes,0);
await Promise.all([el('save').click(),el('save').click()]);
assert.equal(writes,1);
assert.deepEqual([...raw.subarray(28,31)],[2,26,8]);
assert.equal(raw[13],5);
assert.equal(raw.readUInt16LE(14),307);
assert.equal(raw[24],0);
assert.equal(el('review').disabled,true);
assert.equal(el('error').hidden,true);
el('parts').list[0].click();
el('gestures').list[1].click();
el('review').click();
fail=true;
await el('save').click();
assert.equal(writes,2);
assert.equal(el('review').disabled,true);
assert.equal(el('error').hidden,false);
el('reload').click();
await wait();
assert.equal(el('error').hidden,true);
assert.equal(writes,2);
el('parts').list[2].click();
el('actions').list[3].click();
el('review').click();
assert(el('diff').open);
hid.dispatchEvent(Object.assign(new Event('disconnect'),{device:{}}));
await wait();
assert(el('diff').open);
hid.dispatchEvent(Object.assign(new Event('disconnect'),{device}));
await wait();
assert(!el('diff').open);
assert(el('review').disabled);
assert(!el('error').hidden);
assert.equal(writes,2);
console.log('模擬UI合格　9か所・112キー・見本書込なし・4方向・任意角・反転・修飾・差分・二重送信防止・03不変・失敗後停止・再読込・対象機器切断');
