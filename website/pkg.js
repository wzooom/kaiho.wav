/* Joins the chosen plugins' .pkg files into one Mac installer, in the visitor's browser. Nothing is uploaded.
   A flat .pkg is a xar archive: a header, a compressed table of contents, then the files. Each plugin's own files
   are copied as they are; only the list of what to install is new. Also runs in Node 22 for tests:
     node pkg.js out.pkg Dotto-0.1.0.pkg HalfSpeed-0.1.0.pkg */
const joinPkgs=(()=>{
const pipe=async(b,s)=>new Uint8Array(await new Response(new Blob([b]).stream().pipeThrough(s)).arrayBuffer());
const sha=async b=>[...new Uint8Array(await crypto.subtle.digest('SHA-1',b))].map(x=>x.toString(16).padStart(2,'0')).join('');
const x=s=>String(s).replace(/[&<>"]/g,c=>'&#'+c.charCodeAt(0)+';'),pick=(s,r)=>{const m=r.exec(s);if(!m)throw Error('This installer part is damaged.');return m[1]};
async function read(buf){
 const b=new Uint8Array(buf),v=new DataView(b.buffer,b.byteOffset,b.byteLength);if(b.length<28||v.getUint32(0)!==0x78617221)throw Error('This installer part is not a .pkg file.');
 const head=v.getUint16(4),toc=Number(v.getBigUint64(8)),heap=head+toc,xml=new TextDecoder().decode(await pipe(b.subarray(head,heap),new DecompressionStream('deflate')));
 return Promise.all([...xml.matchAll(/<file\b[\s\S]*?<\/file>/g)].map(async([f])=>{
  if(/<type>directory/.test(f))throw Error('This installer part has a folder in it.');
  const d=pick(f,/<data>([\s\S]*?)<\/data>/),at=heap+ +pick(d,/<offset>(\d+)/),bytes=b.subarray(at,at+ +pick(d,/<length>(\d+)/)),sum=pick(d,/<archived-checksum[^>]*>([^<]+)/);
  if(sum.length===40&&await sha(bytes)!==sum)throw Error('This installer part did not download properly.');
  return {name:pick(f,/<name[^>]*>([^<]+)/),data:d,bytes,zip:/x-gzip/.test(d)}}));
}
return async(parts,title='kaiho.wav')=>{
 const list=[];
 for(const {name,buf} of parts){const files=await read(buf),i=files.find(f=>f.name==='PackageInfo');if(!i)throw Error('This installer part is missing its details.');
  const info=new TextDecoder().decode(i.zip?await pipe(i.bytes,new DecompressionStream('deflate')):i.bytes),root=pick(info,/(<pkg-info\b[^>]*>)/);
  list.push({name,files,id:pick(root,/\bidentifier="([^"]+)"/),version:pick(root,/\bversion="([^"]+)"/),kb:pick(info,/installKBytes="(\d+)"/)})}
 const D=new TextEncoder().encode(`<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
 <title>${x(title)}</title>
 <options customize="allow" require-scripts="false" hostArchitectures="arm64,x86_64"/>
 <domains enable_anywhere="false" enable_currentUserHome="true" enable_localSystem="false"/>
 <choices-outline>${list.map(p=>`<line choice="${x(p.id)}"/>`).join('')}</choices-outline>
${list.map((p,i)=>` <choice id="${x(p.id)}" title="${x(p.name)}"><pkg-ref id="${x(p.id)}"/></choice>
 <pkg-ref id="${x(p.id)}" version="${x(p.version)}" installKBytes="${p.kb}" onConclusion="none">#p${i+1}.pkg</pkg-ref>`).join('\n')}
</installer-gui-script>`);
 let at=20,id=0;const heap=[],put=b=>{heap.push(b);const o=at;at+=b.length;return o},ds=await sha(D);
 const plain=`<file id="${++id}"><name>Distribution</name><type>file</type><mode>0644</mode><data><archived-checksum style="sha1">${ds}</archived-checksum><extracted-checksum style="sha1">${ds}</extracted-checksum><encoding style="application/octet-stream"/><size>${D.length}</size><offset>${put(D)}</offset><length>${D.length}</length></data></file>`;
 const dirs=list.map((p,i)=>`<file id="${++id}"><name>p${i+1}.pkg</name><type>directory</type><mode>0755</mode>${p.files.map(f=>`<file id="${++id}"><name>${f.name}</name><type>file</type><mode>0644</mode><data>${f.data.replace(/<offset>\d+/,'<offset>'+put(f.bytes))}</data></file>`).join('')}</file>`).join('');
 const toc=new TextEncoder().encode(`<?xml version="1.0" encoding="UTF-8"?>\n<xar><toc><creation-time>${new Date().toISOString().slice(0,19)}</creation-time><checksum style="sha1"><offset>0</offset><size>20</size></checksum>${plain}${dirs}</toc></xar>`);
 const z=await pipe(toc,new CompressionStream('deflate')),h=new DataView(new ArrayBuffer(28));
 h.setUint32(0,0x78617221);h.setUint16(4,28);h.setUint16(6,1);h.setBigUint64(8,BigInt(z.length));h.setBigUint64(16,BigInt(toc.length));h.setUint32(24,1);
 return new Blob([h,z,await crypto.subtle.digest('SHA-1',z),...heap],{type:'application/octet-stream'});
}})();
if(typeof module!=='undefined'){module.exports=joinPkgs;if(require.main===module)(async()=>{const fs=require('fs'),[,,out,...f]=process.argv;fs.writeFileSync(out,Buffer.from(await (await joinPkgs(f.map(p=>({name:require('path').basename(p).replace(/-[\d.]+\.pkg$/,''),buf:fs.readFileSync(p)})))).arrayBuffer()))})()}
