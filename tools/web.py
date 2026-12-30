#!/usr/bin/env python3
"""Builds every plugin's real sound code for the website, into out/web. Needs WASI_SDK set to a wasi-sdk folder.
Then plays the browser build and the normal build side by side, and fails if they differ."""
import json, os, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sdk, out = os.environ["WASI_SDK"], "out/web"
os.makedirs(out, exist_ok=True); os.makedirs("out/bin", exist_ok=True)
artists = json.load(open("artists.json"))
F = ["-std=c++17", "-O2", "-Icore"]

def leb(n):
    b = bytearray()
    while True:
        b.append(n & 127 | (128 if n > 127 else 0)); n >>= 7
        if not n: return bytes(b)

def build(name):
    low, src = name.lower(), f"plugins/{name}"
    subprocess.run([f"{sdk}/bin/clang++", *F, f"-I{src}", "--target=wasm32-wasip1", "-mexec-model=reactor", "-fno-exceptions", "-fno-rtti",
                    "-Wl,--strip-all", "web/web.cpp", "-o", f"{out}/{low}.wasm"], check=True)
    render = f"out/bin/render-{name}"
    subprocess.run([os.environ.get("CXX", "c++"), *F, "-Itools", f"-I{src}", "tools/render.cpp", "-o", render], check=True)
    info = json.loads(subprocess.run([render, "info"], check=True, capture_output=True, text=True).stdout)
    meta = json.load(open(f"{src}/plugin.json"))
    info = {**{k: meta[k] for k in ("name", "version", "accent", "tagline", "description")}, **info}
    for p in info["presets"]: p["artist"] = artists.get(name, {}).get(p["name"])
    text = json.dumps(info, separators=(",", ":")).encode()   # travels inside the wasm file, so the two can never disagree
    body = leb(5) + b"kaiho" + text
    with open(f"{out}/{low}.wasm", "ab") as f: f.write(b"\0" + leb(len(body)) + body)
    subprocess.run(["node", "tools/web_check.mjs", name, render], check=True)

names = sys.argv[1:] or sorted(p for p in os.listdir("plugins") if os.path.exists(f"plugins/{p}/plugin.json"))
with ThreadPoolExecutor(4) as pool: list(pool.map(build, names))
shutil.copy("web/kaiho-worklet.js", out)
