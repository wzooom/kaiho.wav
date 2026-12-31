// Checks that pkg.js joins installer packages correctly and refuses damaged ones: node test-pkg.cjs
const assert = require('assert');
const { test } = require('node:test');
const joinPkgs = require('./pkg.js');
const { makePackage, readInstaller } = require('./test-packages.cjs');

const join = async (parts) =>
  readInstaller(Buffer.from(await (await joinPkgs(parts)).arrayBuffer()));
const refuses = (bytes, message) =>
  assert.rejects(joinPkgs([{ name: 'Test', buf: bytes }]), { message });

for (const style of ['sha1', 'sha256']) {
  test(`joins two packages with ${style} checksums, leaving their files unchanged`, async () => {
    const first = makePackage({ id: 'wav.kaiho.first', style });
    const second = makePackage({ id: 'wav.kaiho.second', style });
    const files = await join([
      { name: 'First', buf: first.bytes },
      { name: 'Second', buf: second.bytes },
    ]);
    assert.equal(Object.keys(files).length, 7);
    for (const [folder, { contents }] of [
      ['p1.pkg', first],
      ['p2.pkg', second],
    ]) {
      for (const [name, content] of Object.entries(contents))
        assert.deepEqual(files[`${folder}/${name}`], content);
    }
    const distribution = files.Distribution.toString();
    ['first', 'second'].forEach((name, i) => {
      const id = `wav.kaiho.${name}`;
      assert.ok(distribution.includes(`<line choice="${id}"/>`));
      assert.ok(
        distribution.includes(
          `<choice id="${id}" title="${i ? 'Second' : 'First'}"><pkg-ref id="${id}"/></choice>`,
        ),
      );
      assert.match(distribution, new RegExp(`<pkg-ref id="${id}" [^>]*>#p${i + 1}\\.pkg<`));
    });
    assert.match(distribution, /enable_currentUserHome="true" enable_localSystem="false"/);
  });
}

test('names with special characters are safe', async () => {
  const { bytes } = makePackage({ id: 'wav.kaiho.test' });
  const { Distribution } = await join([{ name: 'A & "B" <C>', buf: bytes }]);
  assert.ok(Distribution.toString().includes('title="A &#38; &#34;B&#34; &#60;C&#62;"'));
});

test('refuses damaged packages', async () => {
  for (const style of ['sha1', 'sha256']) {
    const { bytes } = makePackage({ id: 'wav.kaiho.test', style });
    await refuses(bytes.subarray(0, bytes.length - 100), /did not download properly/);
    await refuses(bytes.subarray(0, 60), /did not download properly/);
    const flipped = Buffer.from(bytes);
    flipped[flipped.length - 1] ^= 1;
    await refuses(flipped, /did not download properly/);
    const badTable = Buffer.from(bytes);
    badTable[60] ^= 1;
    await refuses(badTable, /damaged/);
    const badTableChecksum = Buffer.from(bytes);
    badTableChecksum[28 + Number(bytes.readBigUInt64BE(8))] ^= 1;
    await refuses(badTableChecksum, /damaged/);
  }
});

test('refuses files that are not complete packages', async () => {
  await refuses(
    Buffer.from('<!DOCTYPE html><p>Not found, sorry about that</p>'),
    /not a \.pkg file/,
  );
  await refuses(makePackage({ id: 'wav.kaiho.test', leaveOut: 'Payload' }).bytes, /has no Payload/);
  await refuses(makePackage({ id: 'wav.kaiho.test', style: 'md5' }).bytes, /unknown checksum/);
});
