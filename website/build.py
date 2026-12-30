"""Make the copy of the site that Cloudflare Pages serves: python3 build.py <website dir> <out dir>
Stops with an error if anything the page needs is missing, so a broken site is never put online."""
import json, re, shutil, sys
from pathlib import Path
src, out = Path(sys.argv[1]), Path(sys.argv[2])
D = "Free, open-source Audio Units for GarageBand. Hear each one off, then on."
STAR = "%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 16 16'%3E%3Cpath fill='%23b34fb0' d='M8 0l2 6 6 2-6 2-2 6-2-6-6-2 6-2z'/%3E%3C/svg%3E"
html = (src/"index.html").read_text()
html, n = re.subn(r'<meta name="claude:search"[^>]*>', f'''<meta name="description" content="{D}">
<meta property="og:title" content="kaiho.wav">
<meta property="og:description" content="{D}">
<link rel="icon" href="data:image/svg+xml,{STAR}">''', html)
assert n == 1
used = sorted(set(re.findall(r'[\w-]+\.mp3', (src/"demos.js").read_text())))
(out/"audio").mkdir(parents=True, exist_ok=True)
(out/"index.html").write_text(html)
shutil.copyfile(src/"demos.js", out/"demos.js")
for f in ("instruments.js", "downloads.js", "pkg.js", "picker.js", "picker.css", "cursor.js", "cursor.css"): shutil.copyfile(src/f, out/f)
if (src/"downloads").is_dir(): shutil.copytree(src/"downloads", out/"downloads", dirs_exist_ok=True)
shutil.copytree(src/"instruments", out/"instruments", dirs_exist_ok=True)
for f in used: shutil.copyfile(src/"audio"/f, out/"audio"/f)
(out/"404.html").write_text('''<!DOCTYPE html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Page not found | kaiho.wav</title>
<style>body{margin:0;min-height:100vh;display:grid;place-content:center;gap:1rem;padding:1.5rem;background:linear-gradient(135deg,#ffc1bd,#f5a0ee 40%,#9dbcff 70%,#5ce6f9);color:#0d1c42;font:1.1rem system-ui,sans-serif}h1,p{margin:0}a{color:inherit}</style>
<h1>There's nothing at this address.</h1><p><a href="/">Go to kaiho.wav</a></p></html>''')
(out/"_headers").write_text('''/*
  X-Content-Type-Options: nosniff
  X-Frame-Options: DENY
  Referrer-Policy: strict-origin-when-cross-origin
/audio/*
  Cache-Control: public, max-age=86400
''')
for f in re.findall(r'"file":"([\w-]+)"', (src/"instruments.js").read_text()): assert (out/"instruments"/f"{f}.wasm").stat().st_size > 1000, f

def entries(name):
    """The JSON value a generated script assigns, such as `const DEMOS = [...];`."""
    text = (src/name).read_text()
    return json.loads(re.search(r"const \w+ ?= ?([\[{].*[\]}]);?\s*$", text, re.S)[1])

downloads = entries("downloads.js")
plugins = {plugin["name"] for plugin in entries("demos.js")}
assert not downloads or set(downloads) == plugins, "downloads.js must list every plugin on the page, or none"
for name, part in downloads.items():
    assert part["mb"] > 0, name
    assert (out/"downloads"/part["file"]).stat().st_size > 1000, name

big = [p.name for p in out.rglob("*") if p.is_file() and p.stat().st_size > 25 * 2**20]
assert used and not big, big                       # Cloudflare's limit is 25 MiB a file
print(len(used), "clips, ready in", out)
