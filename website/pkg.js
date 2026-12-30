// Joins the chosen plugins' .pkg files into one Mac installer, in the visitor's browser. Nothing is
// uploaded. Each plugin's own files are copied as they are, and only the list of what to install is
// new.
//
// A flat .pkg is a xar archive: a header, a compressed table of contents in XML, then the heap,
// which holds the checksum of the table of contents followed by the files.
//
// This is a plain script, not a module, so that it also runs in Node 22:
//   node pkg.js out.pkg Dotto-0.1.0.pkg HalfSpeed-0.1.0.pkg

const XAR_MAGIC = 0x78617221; // "xar!"
const XAR_VERSION = 1;
const XAR_HEADER_BYTES = 28;
const XAR_CHECKSUM_IS_SHA1 = 1;
const SHA1_BYTES = 20;

/** Takes [{ name, buf }]: each plugin's name and .pkg bytes. Resolves to the installer as a Blob. */
async function joinPkgs(parts, title = 'kaiho.wav') {
  const plugins = [];
  for (const part of parts) plugins.push(await readPlugin(part));

  const heap = createHeap();
  const distribution = new TextEncoder().encode(distributionXml(plugins, title));
  const contents = await contentsXml(distribution, plugins, heap);
  const contentsBytes = new TextEncoder().encode(contents);
  const compressedContents = await transform(contentsBytes, new CompressionStream('deflate'));
  const pieces = [
    xarHeader(compressedContents.length, contentsBytes.length),
    compressedContents,
    await crypto.subtle.digest('SHA-1', compressedContents),
    ...heap.pieces,
  ];
  return new Blob(pieces, { type: 'application/octet-stream' });
}

/** Reads one plugin's .pkg: its files, and the details the new installer has to list. */
async function readPlugin({ name, buf }) {
  const files = await readXar(buf);
  const packageInfo = files.find((file) => file.name === 'PackageInfo');
  if (!packageInfo) throw Error('This installer part is missing its details.');
  const infoBytes = packageInfo.isCompressed
    ? await transform(packageInfo.bytes, new DecompressionStream('deflate'))
    : packageInfo.bytes;
  const info = new TextDecoder().decode(infoBytes);
  const root = findInXml(info, /(<pkg-info\b[^>]*>)/);
  return {
    name,
    files,
    id: findInXml(root, /\bidentifier="([^"]+)"/),
    version: findInXml(root, /\bversion="([^"]+)"/),
    installKBytes: findInXml(info, /installKBytes="(\d+)"/),
  };
}

async function readXar(buffer) {
  const bytes = new Uint8Array(buffer);
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  if (bytes.length < XAR_HEADER_BYTES || view.getUint32(0) !== XAR_MAGIC) {
    throw Error('This installer part is not a .pkg file.');
  }
  const headerSize = view.getUint16(4);
  const heapStart = headerSize + Number(view.getBigUint64(8));
  const compressedContents = bytes.subarray(headerSize, heapStart);
  const contents = await transform(compressedContents, new DecompressionStream('deflate'));
  const xml = new TextDecoder().decode(contents);
  const entries = xml.match(/<file\b[\s\S]*?<\/file>/g) ?? [];
  return Promise.all(entries.map((entry) => readXarFile(entry, bytes.subarray(heapStart))));
}

async function readXarFile(entry, heap) {
  if (/<type>directory/.test(entry)) throw Error('This installer part has a folder in it.');
  const data = findInXml(entry, /<data>([\s\S]*?)<\/data>/);
  const offset = Number(findInXml(data, /<offset>(\d+)/));
  const length = Number(findInXml(data, /<length>(\d+)/));
  const bytes = heap.subarray(offset, offset + length);
  const checksum = findInXml(data, /<archived-checksum[^>]*>([^<]+)/);
  const isSha1 = checksum.length === SHA1_BYTES * 2;
  if (isSha1 && (await sha1Hex(bytes)) !== checksum) {
    throw Error('This installer part did not download properly.');
  }
  return {
    name: findInXml(entry, /<name[^>]*>([^<]+)/),
    data,
    bytes,
    isCompressed: /x-gzip/.test(data),
  };
}

function findInXml(xml, pattern) {
  const match = pattern.exec(xml);
  if (!match) throw Error('This installer part is damaged.');
  return match[1];
}

/** Collects the files of the new archive and tells where each one lands. */
function createHeap() {
  const pieces = [];
  let end = SHA1_BYTES;
  return {
    pieces,
    add(bytes) {
      const offset = end;
      pieces.push(bytes);
      end += bytes.length;
      return offset;
    },
  };
}

/** The list the macOS installer shows, with a choice for each plugin. */
function distributionXml(plugins, title) {
  const outline = plugins.map(({ id }) => `<line choice="${escapeXml(id)}"/>`);
  return `<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
 <title>${escapeXml(title)}</title>
 <options customize="allow" require-scripts="false" hostArchitectures="arm64,x86_64"/>
 <domains enable_anywhere="false" enable_currentUserHome="true" enable_localSystem="false"/>
 <choices-outline>${outline.join('')}</choices-outline>
${plugins.map(choiceXml).join('\n')}
</installer-gui-script>`;
}

function choiceXml(plugin, index) {
  const id = escapeXml(plugin.id);
  const version = escapeXml(plugin.version);
  return ` <choice id="${id}" title="${escapeXml(plugin.name)}"><pkg-ref id="${id}"/></choice>
 <pkg-ref id="${id}" version="${version}" installKBytes="${plugin.installKBytes}" onConclusion="none">#${folderName(index)}</pkg-ref>`;
}

const folderName = (index) => `p${index + 1}.pkg`;

/** The table of contents: the distribution file, then a folder for each plugin. Fills the heap. */
async function contentsXml(distribution, plugins, heap) {
  let lastId = 0;
  const nextId = () => {
    lastId += 1;
    return lastId;
  };
  const checksum = await sha1Hex(distribution);
  const size = distribution.length;
  const distributionData = [
    `<archived-checksum style="sha1">${checksum}</archived-checksum>`,
    `<extracted-checksum style="sha1">${checksum}</extracted-checksum>`,
    '<encoding style="application/octet-stream"/>',
    `<size>${size}</size><offset>${heap.add(distribution)}</offset><length>${size}</length>`,
  ].join('');
  const distributionEntry = fileXml(nextId(), 'Distribution', distributionData);

  const folders = plugins.map((plugin, index) => {
    const folderId = nextId();
    const files = plugin.files.map((file) => {
      const data = file.data.replace(/<offset>\d+/, `<offset>${heap.add(file.bytes)}`);
      return fileXml(nextId(), file.name, data);
    });
    const name = folderName(index);
    return `<file id="${folderId}"><name>${name}</name><type>directory</type><mode>0755</mode>${files.join('')}</file>`;
  });

  const creationTime = new Date().toISOString().slice(0, 19);
  return [
    '<?xml version="1.0" encoding="UTF-8"?>\n<xar><toc>',
    `<creation-time>${creationTime}</creation-time>`,
    `<checksum style="sha1"><offset>0</offset><size>${SHA1_BYTES}</size></checksum>`,
    distributionEntry,
    ...folders,
    '</toc></xar>',
  ].join('');
}

const fileXml = (id, name, data) =>
  `<file id="${id}"><name>${name}</name><type>file</type><mode>0644</mode><data>${data}</data></file>`;

function xarHeader(compressedLength, uncompressedLength) {
  const header = new DataView(new ArrayBuffer(XAR_HEADER_BYTES));
  header.setUint32(0, XAR_MAGIC);
  header.setUint16(4, XAR_HEADER_BYTES);
  header.setUint16(6, XAR_VERSION);
  header.setBigUint64(8, BigInt(compressedLength));
  header.setBigUint64(16, BigInt(uncompressedLength));
  header.setUint32(24, XAR_CHECKSUM_IS_SHA1);
  return header;
}

/** Runs bytes through a compression or decompression stream. */
async function transform(bytes, stream) {
  const output = new Blob([bytes]).stream().pipeThrough(stream);
  return new Uint8Array(await new Response(output).arrayBuffer());
}

async function sha1Hex(bytes) {
  const digest = new Uint8Array(await crypto.subtle.digest('SHA-1', bytes));
  return [...digest].map((byte) => byte.toString(16).padStart(2, '0')).join('');
}

function escapeXml(text) {
  return String(text).replace(/[&<>"]/g, (character) => `&#${character.charCodeAt(0)};`);
}

async function joinFiles([outputPath, ...inputPaths]) {
  const fs = require('fs');
  const path = require('path');
  const parts = inputPaths.map((inputPath) => ({
    name: path.basename(inputPath).replace(/-[\d.]+\.pkg$/, ''),
    buf: fs.readFileSync(inputPath),
  }));
  const installer = await joinPkgs(parts);
  fs.writeFileSync(outputPath, Buffer.from(await installer.arrayBuffer()));
}

if (typeof module !== 'undefined') {
  module.exports = joinPkgs;
  if (require.main === module) joinFiles(process.argv.slice(2));
}
