import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {attachAssets, bootPicture, crc32, encodeText, makeContacts, makePass, readLosehuPass, view, writeLCD, writeStartup} from '../web/olafi.js';

const data = Uint8Array.from(readFileSync(process.argv[2]));
const base = 0x102000;
const memory = new Uint8Array(0x20000).fill(255);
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
