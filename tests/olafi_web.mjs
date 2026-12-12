import {supportsRuntime} from '../web/radio.js';
import assert from 'node:assert/strict';
import {readFileSync,writeFileSync} from 'node:fs';
import {attachAssets, bootPicture, logoRect, crc32, encodeText, makeContacts, makePass, readLosehuPass, view, writeLCD, writeStartup} from '../web/olafi.js';

import {makeCatalogue,readLosehuCatalogue} from '../web/tle.js';

// Fixed-width elements based on the upstream near-Earth SGP4 test cases.
function line(s) {
  assert.equal(s.length,68);
  return s+[...s].reduce((n,c)=>n+(c==='-'?1:Number(c)||0),0)%10;
}
const row1='1 06251U 62025E   26345.00000000  .00008885  00000-0  12808-3 0  398';
const row2='2 06251  58.0579  54.0425 0030035 139.1568 221.1854 15.56387291  677';
const elements = (id) => [row1,row2].map(s=>line(s.replace('06251',id))).join('\n');
const cat = makeCatalogue('0 SAMPLE A\n'+elements('06251')+'\nSAMPLE B\n'+elements('22312'), {lat:0,lon:0,height:0});
assert.equal(cat.length,140);
assert.equal(view(cat).getUint32(4,true),2);
assert.equal(view(cat).getUint32(40,true),Date.UTC(2026,0,345)/1000);
assert.ok(Math.abs(view(cat).getFloat32(44,true)-.00012808)<1e-9);
assert.throws(()=>makeCatalogue(elements('06251').replace('139.1568','139.1567')),/校验/);
assert.throws(()=>makeCatalogue(elements('06251')+'\n'+elements('06251')),/重复/);
assert.throws(()=>makeCatalogue(elements('06251'),{lat:'0'}),/经纬度/);
assert.equal(makeCatalogue(elements('06251')).length,80);
assert.equal(makeCatalogue(Array.from({length:45},(_,i)=>elements(String(i).padStart(5,'0'))).join('\n')).length,2720);
assert.throws(()=>makeCatalogue(Array.from({length:46},(_,i)=>elements(String(i).padStart(5,'0'))).join('\n')),/45/);
const configured = makeCatalogue('0 SAMPLE A\n'+elements('06251')+'\nSAMPLE B\n'+elements('22312'),
  {lat:4,lon:-23,height:0},'06251,145.8,435,67\n22312,145.9,0');
assert.equal(view(configured).getUint32(140,true),14580000);
assert.equal(view(configured).getUint32(144,true),43500000);
assert.equal(view(configured).getUint16(148,true),670);
assert.equal(view(configured).getUint32(156,true),0);
const image = new Uint8Array(0x20000).fill(255), off=0x1e200;
const enc=new TextEncoder(); image.set(enc.encode('SAMPLE A\0'),off);
const [a,b]=elements('06251').split('\n');image.set(enc.encode(a+b),off+9);
view(image).setUint16(off+147,670,true);view(image).setUint32(off+151,43500000,true);view(image).setUint32(off+155,14580000,true);
assert.deepEqual(readLosehuCatalogue(image,{lat:0,lon:0}),makeCatalogue('SAMPLE A\n'+elements('06251'), {lat:0,lon:0}, '06251,145.8,435,67'));
if (process.argv[4]) writeFileSync(process.argv[4],configured);

const data = Uint8Array.from(readFileSync(process.argv[2]));
const base = 0x102000;
const memory = new Uint8Array(33 * 4096).fill(255);
let writes = 0;
const radio = {
  async readPhysical(address, size) { return memory.slice(address - base, address - base + size); },
  async writeResource(address, src) {
    writes++;
    if (src) {
      const i = address - base;
      for (let j = 0; j < src.length; j++) assert.equal(src[j] & memory[i+j], src[j]);
      memory.set(src, i);
    } else {
      assert.equal(address % 4096, 0);
      memory.fill(255, address - base, address - base + 4096);
    }
  },
};
const progress = () => {};
// Upgrading a recognised v0.1 header must also preflight the added sector.
memory.set(data.subarray(0,16));
view(memory).setUint32(8,true,32*4096-16);
memory[32*4096+32]=0;
await assert.rejects(writeLCD(radio,data, progress), /扩展资源区/);
assert.equal(writes,0);
memory.fill(255);
memory[0x8000] = 3;
await assert.rejects(writeLCD(radio, data, progress), /其他固件/);
assert.equal(writes, 0);
memory[0x8000] = 255;
const failAfter = {
  ...radio,
  async writeResource(address, src) {
    if (writes === 9) throw Error('interrupted');
    await radio.writeResource(address, src);
  }
};
await assert.rejects(writeLCD(failAfter, data, progress), /interrupted/);
assert.equal(view(memory).getUint32(12, true), 0xffffffff);
await writeLCD(radio, data, progress);
assert.deepEqual(memory.slice(0, data.length), data);
writes = 0;
await writeLCD(radio, data, progress);
assert.equal(writes, 0);

assert.equal(crc32(new TextEncoder().encode('123456789')), 0xcbf43926);
assert.deepEqual([...encodeText('中A', 4)], [0xd6, 0xd0, 65, 0]);
assert.throws(() => encodeText('中文', 3));
assert.throws(() => encodeText('🛰', 16));
assert.ok(supportsRuntime('Olafi v0.2.3') && supportsRuntime('F4HWN v7.0.0'));
assert.ok(!supportsRuntime('Olafi') && !supportsRuntime('8.01.49'));
assert.deepEqual(logoRect(128,64,100), [0,0,128,64]);
assert.deepEqual(logoRect(128,64,90), [0,3,128,58]);
assert.deepEqual(logoRect(200,200,90), [32,3,64,58]);
assert.deepEqual(logoRect(320,80,90), [0,17,128,29]);
assert.deepEqual(logoRect(60,180,110), [54,0,19,64]);
const bitmap = new Uint8ClampedArray(128 * 64 * 4).fill(255);
bitmap.fill(0, 4 * (128 * 9 + 3), 4 * (128 * 9 + 3) + 3);
const packed = bootPicture({data: bitmap});
assert.equal(packed[128 + 3], 2);
assert.equal(packed.reduce((x, y) => x + y), 2);

const logical = new Uint8Array(65536);
await writeStartup({logicalWrite: async (address, src) => logical.set(src, address)}, ['中国', 'Olafi'], packed);
assert.deepEqual(logical.subarray(0xa0c8, 0xa0cc), encodeText('中国', 4));
assert.equal(view(logical).getUint32(0xc004, true), crc32(packed));
assert.deepEqual(logical.slice(0xc008, 0xc408), packed);

assert.equal(new TextDecoder().decode(logical.slice(0xc408,0xc40c)), 'OFT2');
assert.equal(view(logical).getUint32(0xc40c,true), crc32(packed));

const pass = makePass('SAT', 1800000000, 2, [[0, 14580000], [0, 14579999]]);
assert.equal(view(pass).getUint32(28, true), 14580000);
const up = new Uint8Array(0x20000);
up.set(new TextEncoder().encode('SAT'), 0x2ba0);
view(up).setUint32(0x2bbc, 1800000000 - 946684800, true);
view(up).setUint16(0x2bb6, 4, true);
view(up).setUint32(0x1e204, 14580000, true);
view(up).setUint32(0x1e20c, 14579999, true);
assert.deepEqual(readLosehuPass(up), pass);
const mdc = makeContacts('1234,中国\n4321,TEST');
assert.equal(view(mdc).getUint16(0), 0x1234);
assert.throws(() => makeContacts('1234,A\n1234,B'));
const app = Uint8Array.from(readFileSync(process.argv[3]));
const newApp = attachAssets(app, mdc);
assert.equal(view(newApp).getUint16(60, true), mdc.length);
assert.equal(view(newApp).getUint16(62, true), crc32(mdc) & 65535);
assert.deepEqual(newApp.slice(app.length), mdc);
console.log('Studio resource bounds, interrupted install, boot logo/text, losehu pass import and App assets passed');
