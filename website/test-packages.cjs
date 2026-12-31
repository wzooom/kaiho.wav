// Made-up installer packages for the tests, and a reader that checks the joined result.
// Written with Node's zlib and crypto, separately from pkg.js, so a mistake there can't hide here.
const assert = require('assert');
const { createHash, randomBytes } = require('crypto');
const { deflateSync, inflateSync } = require('zlib');

const HEADER_SIZE = 28;
const hash = (style, bytes) => createHash(style).update(bytes).digest();

function writeXar(tableXml, style, heap) {
  const table = deflateSync(tableXml);
  const header = Buffer.alloc(HEADER_SIZE);
  header.write('xar!');
  header.writeUInt16BE(HEADER_SIZE, 4);
  header.writeUInt16BE(1, 6);
  header.writeBigUInt64BE(BigInt(table.length), 8);
  header.writeBigUInt64BE(BigInt(Buffer.byteLength(tableXml)), 16);
  header.writeUInt32BE(1, 24);
  return Buffer.concat([header, table, hash(style, table), ...heap]);
}

/* A component package like the ones pkgbuild makes. `leaveOut` drops one of its files. */
function makePackage({ id, style = 'sha1', leaveOut }) {
  const info =
    `<pkg-info identifier="${id}" version="0.1.0" install-location="/Library/Audio/Plug-Ins/Components">` +
    '<payload numberOfFiles="9" installKBytes="2100"/></pkg-info>';
  const contents = {
    PackageInfo: Buffer.from(info),
    Bom: randomBytes(3000),
    Payload: randomBytes(50000),
  };
  delete contents[leaveOut];

  const heap = [];
  let offset = hash(style, '').length;
  let entries = '';
  for (const [name, content] of Object.entries(contents)) {
    const zipped = name !== 'Payload';
    const stored = zipped ? deflateSync(content) : content;
    entries +=
      `<file id="${heap.length + 1}"><data><length>${stored.length}</length><offset>${offset}</offset><size>${content.length}</size>` +
      `<encoding style="application/${zipped ? 'x-gzip' : 'octet-stream'}"/>` +
      `<extracted-checksum style="${style}">${hash(style, content).toString('hex')}</extracted-checksum>` +
      `<archived-checksum style="${style}">${hash(style, stored).toString('hex')}</archived-checksum></data>` +
      `<type>file</type><name>${name}</name></file>`;
    heap.push(stored);
    offset += stored.length;
  }
  const checksum = `<checksum style="${style}"><size>${hash(style, '').length}</size><offset>0</offset></checksum>`;
  return { bytes: writeXar(`<xar><toc>${checksum}${entries}</toc></xar>`, style, heap), contents };
}

/* Reads an installer, checks every checksum, and returns its files by path. */
function readInstaller(bytes) {
  assert.equal(bytes.toString('latin1', 0, 4), 'xar!');
  assert.equal(bytes.readUInt16BE(4), HEADER_SIZE);
  assert.equal(bytes.readUInt32BE(24), 1, 'the header says SHA-1');
  const heapStart = HEADER_SIZE + Number(bytes.readBigUInt64BE(8));
  const table = bytes.subarray(HEADER_SIZE, heapStart);
  const xml = inflateSync(table).toString();
  assert.equal(Buffer.byteLength(xml), Number(bytes.readBigUInt64BE(16)));
  assert.deepEqual(bytes.subarray(heapStart, heapStart + 20), hash('sha1', table));

  const files = {};
  const folders = [];
  let end = 20;
  for (const [token, inside] of xml.matchAll(/<file id="\d+">(.*?)(?=<file |<\/file>)|<\/file>/g)) {
    if (token === '</file>') {
      folders.pop();
      continue;
    }
    const value = (pattern) => inside.match(pattern)[1];
    folders.push(value(/<name>(.*?)<\/name>/));
    if (inside.includes('<type>directory')) continue;
    const start = Number(value(/<offset>(\d+)/));
    const length = Number(value(/<length>(\d+)/));
    assert.equal(start, end, 'files follow each other without gaps');
    end = start + length;
    const stored = bytes.subarray(heapStart + start, heapStart + end);
    const [, style, checksum] = inside.match(/<archived-checksum style="(\w+)">(\w+)/);
    assert.equal(hash(style, stored).toString('hex'), checksum);
    const content = inside.includes('x-gzip') ? inflateSync(stored) : stored;
    const [, extractedStyle, extracted] = inside.match(/<extracted-checksum style="(\w+)">(\w+)/);
    assert.equal(hash(extractedStyle, content).toString('hex'), extracted);
    assert.equal(content.length, Number(value(/<size>(\d+)/)));
    files[folders.join('/')] = content;
  }
  assert.equal(heapStart + end, bytes.length, 'nothing is missing or left over');
  return files;
}

module.exports = { makePackage, readInstaller };
