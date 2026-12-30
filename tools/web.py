#!/usr/bin/env python3
"""Builds every plugin's real sound code for the website, into out/web.

Then plays the browser build and the normal build side by side, and fails if they differ.
Usage: tools/web.py [Name ...]. Needs WASI_SDK set to a wasi-sdk folder.
"""

import json
import os
import pathlib
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT = pathlib.Path("out/web")
BIN = pathlib.Path("out/bin")
CXX_FLAGS = ["-std=c++17", "-O2", "-Icore"]
WASM_FLAGS = [
    "--target=wasm32-wasip1",
    "-mexec-model=reactor",
    "-fno-exceptions",
    "-fno-rtti",
    "-Wl,--strip-all",
]
CUSTOM_SECTION = b"\0"
SECTION_NAME = b"kaiho"


def leb128(number):
    """The variable-length number format that wasm files use: seven bits a byte, lowest first."""
    encoded = bytearray()
    while number > 127:
        encoded.append(number & 127 | 128)
        number >>= 7
    encoded.append(number)
    return bytes(encoded)


def build_wasm(source, wasm):
    compiler = f"{os.environ['WASI_SDK']}/bin/clang++"
    command = [compiler, *CXX_FLAGS, f"-I{source}", *WASM_FLAGS, "web/web.cpp", "-o", wasm]
    subprocess.run(command, check=True)


def build_renderer(source, render):
    compiler = os.environ.get("CXX", "c++")
    includes = ["-Itools", f"-I{source}"]
    command = [compiler, *CXX_FLAGS, *includes, "tools/render.cpp", "-o", render]
    subprocess.run(command, check=True)


def plugin_info(name, source, render):
    """What the website needs to know about a plugin: its description, knobs and presets."""
    meta = json.loads((source / "plugin.json").read_text())
    info = {key: meta[key] for key in ("name", "version", "accent", "tagline", "description")}
    rendered = subprocess.run([render, "info"], check=True, capture_output=True, text=True)
    info.update(json.loads(rendered.stdout))
    credit = json.loads(pathlib.Path("artists.json").read_text()).get(name, {})
    for preset in info["presets"]:
        preset["artist"] = credit.get(preset["name"])
    return info


def append_info(wasm, info):
    """Puts the info inside the wasm file, so that the two can never disagree."""
    text = json.dumps(info, separators=(",", ":")).encode()
    body = leb128(len(SECTION_NAME)) + SECTION_NAME + text
    with open(wasm, "ab") as file:
        file.write(CUSTOM_SECTION + leb128(len(body)) + body)


def build(name):
    source = pathlib.Path("plugins") / name
    wasm = OUT / f"{name.lower()}.wasm"
    render = BIN / f"render-{name}"
    build_wasm(source, wasm)
    build_renderer(source, render)
    append_info(wasm, plugin_info(name, source, render))
    subprocess.run(["node", "tools/web_check.mjs", name, render], check=True)


def main():
    os.chdir(ROOT)
    OUT.mkdir(parents=True, exist_ok=True)
    BIN.mkdir(parents=True, exist_ok=True)
    every_plugin = sorted(path.parent.name for path in ROOT.glob("plugins/*/plugin.json"))
    names = sys.argv[1:] or every_plugin
    with ThreadPoolExecutor(4) as pool:
        list(pool.map(build, names))  # asking for the results raises any error
    shutil.copy("web/kaiho-worklet.js", OUT)


if __name__ == "__main__":
    main()
