/* Joins the chosen plugins' .pkg files into one Mac installer, in the visitor's browser. Nothing is uploaded.

   A .pkg is a xar archive: a header, a compressed table of contents, the table's checksum, then the files.
   Each plugin's own files are copied unchanged. Only the list of what to install is new.

   In Node: node pkg.js out.pkg Dotto-0.1.0.pkg HalfSpeed-0.1.0.pkg */

const joinPkgs = (() => {
  const XAR_MAGIC = 0x78617221; // "xar!"
  const HEADER_SIZE = 28;
  const SHA1_SIZE = 20;
  const DIGESTS = { sha1: 'SHA-1', sha256: 'SHA-256', sha512: 'SHA-512' };
  const DAMAGED = 'This installer part is damaged.';

  const encode = (text) => new TextEncoder().encode(text);
  const decode = (bytes) => new TextDecoder().decode(bytes);
  const escapeXml = (text) => String(text).replace(/[&<>"]/g, (char) => `&#${char.charCodeAt(0)};`);

  async function runThrough(stream, bytes) {
    const output = new Blob([bytes]).stream().pipeThrough(stream);
    return new Uint8Array(await new Response(output).arrayBuffer());
  }

  const deflate = (bytes) => runThrough(new CompressionStream('deflate'), bytes);

  async function inflate(bytes) {
    try {
      return await runThrough(new DecompressionStream('deflate'), bytes);
    } catch {
      throw Error(DAMAGED);
    }
  }

  async function hexDigest(style, bytes) {
    const algorithm = DIGESTS[style.toLowerCase()];
    if (!algorithm) throw Error(`This installer part uses an unknown checksum, ${style}.`);
    const digest = new Uint8Array(await crypto.subtle.digest(algorithm, bytes));
    return [...digest].map((byte) => byte.toString(16).padStart(2, '0')).join('');
  }

  /* Returns what the pattern's groups matched. */
  function find(text, pattern) {
    const match = pattern.exec(text);
    if (!match) throw Error(DAMAGED);
    return match.slice(1);
  }

  /* Like subarray, but refuses to run past the end, which is what a cut-off download does. */
  function slice(bytes, start, length) {
    if (start + length > bytes.length)
      throw Error('This installer part did not download properly.');
    return bytes.subarray(start, start + length);
  }

  async function readTableOfContents(bytes) {
    const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    if (bytes.length < HEADER_SIZE || view.getUint32(0) !== XAR_MAGIC)
      throw Error('This installer part is not a .pkg file.');
    const headerSize = view.getUint16(4);
    const compressed = slice(bytes, headerSize, Number(view.getBigUint64(8)));
    const xml = decode(await inflate(compressed));
    const heapStart = headerSize + compressed.length;

    const [style, checksum] = find(xml, /<checksum style="(\w+)">([\s\S]*?)<\/checksum>/);
    const [offset] = find(checksum, /<offset>(\d+)/);
    const [size] = find(checksum, /<size>(\d+)/);
    const expected = slice(bytes, heapStart + Number(offset), Number(size));
    const expectedHex = [...expected].map((byte) => byte.toString(16).padStart(2, '0')).join('');
    if ((await hexDigest(style, compressed)) !== expectedHex) throw Error(DAMAGED);
    return { xml, heapStart };
  }

  async function readFile(bytes, heapStart, entry) {
    if (/<type>directory/.test(entry)) throw Error('This installer part has a folder in it.');
    const [name] = find(entry, /<name>([\w.-]+)<\/name>/);
    const [data] = find(entry, /<data>([\s\S]*?)<\/data>/);
    const [offset] = find(data, /<offset>(\d+)/);
    const [length] = find(data, /<length>(\d+)/);
    const [style, checksum] = find(data, /<archived-checksum style="(\w+)">(\w+)/);
    const content = slice(bytes, heapStart + Number(offset), Number(length));
    if ((await hexDigest(style, content)) !== checksum)
      throw Error('This installer part did not download properly.');
    return { name, data, content, compressed: data.includes('x-gzip') };
  }

  async function readPackage({ name, buf }) {
    const bytes = new Uint8Array(buf);
    const { xml, heapStart } = await readTableOfContents(bytes);
    const entries = xml.match(/<file\b[\s\S]*?<\/file>/g) || [];
    const files = await Promise.all(entries.map((entry) => readFile(bytes, heapStart, entry)));
    for (const needed of ['PackageInfo', 'Bom', 'Payload']) {
      if (!files.some((file) => file.name === needed))
        throw Error(`This installer part has no ${needed}.`);
    }

    const infoFile = files.find((file) => file.name === 'PackageInfo');
    const info = decode(infoFile.compressed ? await inflate(infoFile.content) : infoFile.content);
    const [root] = find(info, /(<pkg-info\b[^>]*>)/);
    const [id] = find(root, /\bidentifier="([\w.-]+)"/);
    const [version] = find(root, /\bversion="([\w.-]+)"/);
    const [installKBytes] = find(info, /installKBytes="(\d+)"/);
    return { name, files, id, version, installKBytes };
  }

  /* What the Mac's Installer reads first: the title, where things go, and the packages inside. */
  function distributionXml(title, packages) {
    const lines = packages.map(({ id }) => `<line choice="${id}"/>`);
    const choices = packages.map(
      ({ id, name, version, installKBytes }, i) => `
 <choice id="${id}" title="${escapeXml(name)}"><pkg-ref id="${id}"/></choice>
 <pkg-ref id="${id}" version="${version}" installKBytes="${installKBytes}" onConclusion="none">#p${i + 1}.pkg</pkg-ref>`,
    );
    return `<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
 <title>${escapeXml(title)}</title>
 <options customize="allow" require-scripts="false" hostArchitectures="arm64,x86_64"/>
 <domains enable_anywhere="false" enable_currentUserHome="true" enable_localSystem="false"/>
 <choices-outline>${lines.join('')}</choices-outline>${choices.join('')}
</installer-gui-script>`;
  }

  async function buildArchive(distribution, packages) {
    const heap = [];
    let heapSize = SHA1_SIZE; // the table's own checksum comes first
    let lastId = 0;

    function store(content) {
      const offset = heapSize;
      heap.push(content);
      heapSize += content.length;
      return offset;
    }

    function fileEntry(name, data) {
      return `<file id="${++lastId}"><name>${name}</name><type>file</type><mode>0644</mode><data>${data}</data></file>`;
    }

    function folderEntry(name, files) {
      const id = ++lastId;
      const entries = files.map((file) =>
        fileEntry(file.name, file.data.replace(/<offset>\d+/, `<offset>${store(file.content)}`)),
      );
      return `<file id="${id}"><name>${name}</name><type>directory</type><mode>0755</mode>${entries.join('')}</file>`;
    }

    const size = distribution.length;
    const checksum = await hexDigest('sha1', distribution);
    const distributionEntry = fileEntry(
      'Distribution',
      `<archived-checksum style="sha1">${checksum}</archived-checksum>` +
        `<extracted-checksum style="sha1">${checksum}</extracted-checksum><encoding style="application/octet-stream"/>` +
        `<size>${size}</size><offset>${store(distribution)}</offset><length>${size}</length>`,
    );
    const folders = packages.map((plugin, i) => folderEntry(`p${i + 1}.pkg`, plugin.files));

    const table = encode(
      '<?xml version="1.0" encoding="UTF-8"?>\n<xar><toc>' +
        `<creation-time>${new Date().toISOString().slice(0, 19)}</creation-time>` +
        `<checksum style="sha1"><offset>0</offset><size>${SHA1_SIZE}</size></checksum>` +
        `${distributionEntry}${folders.join('')}</toc></xar>`,
    );
    const compressedTable = await deflate(table);

    const header = new DataView(new ArrayBuffer(HEADER_SIZE));
    header.setUint32(0, XAR_MAGIC);
    header.setUint16(4, HEADER_SIZE);
    header.setUint16(6, 1); // format version
    header.setBigUint64(8, BigInt(compressedTable.length));
    header.setBigUint64(16, BigInt(table.length));
    header.setUint32(24, 1); // SHA-1

    const tableChecksum = await crypto.subtle.digest('SHA-1', compressedTable);
    return new Blob([header, compressedTable, tableChecksum, ...heap], {
      type: 'application/octet-stream',
    });
  }

  /* parts: [{ name: 'Dotto', buf: the .pkg file's bytes }]. Returns the installer as a Blob. */
  return async function joinPkgs(parts, title = 'kaiho.wav') {
    const packages = await Promise.all(parts.map(readPackage));
    return buildArchive(encode(distributionXml(title, packages)), packages);
  };
})();

if (typeof module !== 'undefined') {
  module.exports = joinPkgs;
  if (require.main === module) runFromCommandLine();
}

async function runFromCommandLine() {
  const fs = require('fs');
  const path = require('path');
  const [output, ...inputs] = process.argv.slice(2);
  const parts = inputs.map((file) => ({
    name: path.basename(file).replace(/-[\d.]+\.pkg$/, ''),
    buf: fs.readFileSync(file),
  }));
  const installer = await joinPkgs(parts);
  fs.writeFileSync(output, Buffer.from(await installer.arrayBuffer()));
}
