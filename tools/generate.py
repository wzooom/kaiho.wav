#!/usr/bin/env python3
"""Turns each plugins/<Name>/ into an iPlug2 project under the build folder. CMake runs this.

Usage: tools/generate.py <output folder>. Prints the plugin names, separated by semicolons.
"""
import json, math, pathlib, plistlib, re, shutil, sys
ROOT = pathlib.Path(__file__).resolve().parent.parent
TYPES = {"effect": ("aufx", 0, "1-1 1-2 2-2", 0), "instrument": ("aumu", 1, "0-2", 1)}

def put(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists() or path.read_text() != text: path.write_text(text)

def q(s): return json.dumps(s, ensure_ascii=False)

def main():
    out = pathlib.Path(sys.argv[1]); brand = json.loads((ROOT / "brand.json").read_text()); artists = json.loads((ROOT / "artists.json").read_text()); names, ids = [], {}
    for f in sorted(ROOT.glob("plugins/*/plugin.json")):
        src, n, p = f.parent, f.parent.name, json.loads(f.read_text()); code, plugtype, io, midi = TYPES[p["type"]]
        if not re.fullmatch(r"[A-Za-z][A-Za-z0-9]+", n): sys.exit(f"{n}: folder names are letters and digits only")
        if len(p["id"]) != 4 or p["id"].islower() or p["id"] in ids: sys.exit(f"{n}: id must be four characters, unique, with a capital")
        ids[p["id"]] = n; ver = [int(x) for x in p["version"].split(".")]; hexv = ver[0] << 16 | ver[1] << 8 | ver[2]
        dsp = (src / "dsp.h").read_text(); table = dsp[dsp.index("kPresets[]"):]; table = table[:table.index("};")]
        presets = re.findall(r'\{\s*"((?:[^"\\]|\\.)*)"\s*,\s*\{', table); credit = artists.get(n, {})
        if set(credit) - set(presets): sys.exit(f"{n}: artists.json names presets that do not exist: {set(credit) - set(presets)}")
        body = dsp[dsp.index("kParams["):]; count = len(re.findall(r"gs::Param::(?:knob|choice|toggle)\(", body[:body.index("};")]))
        d = out / n; accent = [int(p["accent"][i:i + 2], 16) for i in (0, 2, 4)]
        height = 64 + 8 + 150 + 14 + math.ceil(count / 6) * 110 + 26
        put(d / "names.h", "#pragma once\n// Made by tools/generate.py from artists.json.\nnamespace names {\n"
            f"constexpr const char* kShown[] = {{{', '.join(q(credit.get(x, x)) for x in presets)}}};\n"
            f"constexpr const char* kAbout[] = {{{', '.join(q(x if x in credit else '') for x in presets)}}};\n"
            f"constexpr bool kHasArtists = {'true' if credit else 'false'};\nconstexpr const char* kArtistNote = {q(brand['artist_note'])};\n}}\n")
        copyright = f"Copyright {brand['year']} {brand['name']}"
        put(d / "config.h", f"""#define PLUG_NAME {q(p['name'])}
#define PLUG_MFR {q(brand['name'])}
#define PLUG_VERSION_HEX 0x{hexv:08x}
#define PLUG_VERSION_STR "{p['version']}"
#define PLUG_UNIQUE_ID '{p['id']}'
#define PLUG_MFR_ID '{brand['code']}'
#define PLUG_URL_STR {q(brand['url'])}
#define PLUG_EMAIL_STR ""
#define PLUG_COPYRIGHT_STR {q(copyright)}
#define PLUG_CLASS_NAME GS_{n}
#define BUNDLE_NAME "{n}"
#define BUNDLE_MFR "{brand['identifier']}"
#define BUNDLE_DOMAIN "com"
#define SHARED_RESOURCES_SUBPATH "{n}"
#define PLUG_CHANNEL_IO "{io}"
#define PLUG_LATENCY 0
#define PLUG_TYPE {plugtype}
#define PLUG_DOES_MIDI_IN {midi}
#define PLUG_DOES_MIDI_OUT 0
#define PLUG_DOES_MPE 0
#define PLUG_DOES_STATE_CHUNKS 0
#define PLUG_HAS_UI 1
#define PLUG_WIDTH 720
#define PLUG_HEIGHT {height}
#define PLUG_FPS 60
#define PLUG_SHARED_RESOURCES 0
#define PLUG_HOST_RESIZE 0
#define PLUG_ACCENT_R {accent[0]}
#define PLUG_ACCENT_G {accent[1]}
#define PLUG_ACCENT_B {accent[2]}
#define AUV2_ENTRY GS_{n}_Entry
#define AUV2_ENTRY_STR "GS_{n}_Entry"
#define AUV2_FACTORY GS_{n}_Factory
#define AUV2_VIEW_CLASS GS_{n}_View
#define AUV2_VIEW_CLASS_STR "GS_{n}_View"
#define APP_NUM_CHANNELS 2
#define APP_N_VECTOR_WAIT 0
#define APP_MULT 1
#define APP_COPY_AUV3 0
#define APP_SIGNAL_VECTOR_SIZE 64
""")
        put(d / "resources" / f"{n}-AU-Info.plist", plistlib.dumps({
            "AudioComponents": [dict(description=p["tagline"], factoryFunction=f"GS_{n}_Factory", manufacturer=brand["code"], name=f"{brand['name']}: {p['name']}", sandboxSafe=True, subtype=p["id"], type=code, version=hexv)],
            "AudioUnit Version": f"0x{hexv:08x}", "CFBundleDevelopmentRegion": "English", "CFBundleExecutable": n, "CFBundleGetInfoString": f"{p['name']} {p['version']}, {copyright}",
            "CFBundleIdentifier": f"com.{brand['identifier']}.audiounit.{n}", "CFBundleInfoDictionaryVersion": "6.0", "CFBundleName": n, "CFBundlePackageType": "BNDL", "CFBundleShortVersionString": p["version"],
            "CFBundleSignature": p["id"], "CFBundleVersion": p["version"], "CSResourcesFileMapped": True, "LSMinimumSystemVersion": "11.0", "NSPrincipalClass": f"GS_{n}_View"}).decode())
        for x in ("Plugin.cpp", "Plugin.h", "Window.h"): put(d / x, (ROOT / "core/plugin" / x).read_text())
        ex = ROOT / "iPlug2/Examples/IPlugEffect/resources"
        for x in ("resource.h", "main.rc", "main.rc_mac_dlg", "main.rc_mac_menu"): put(d / "resources" / x, (ex / x).read_text(errors="replace").replace("IPlugEffect", n))
        (d / "resources/fonts").mkdir(parents=True, exist_ok=True)
        for x in ROOT.glob("fonts/*.ttf"): shutil.copyfile(x, d / "resources/fonts" / x.name)
        put(d / "CMakeLists.txt", f"""project({n} VERSION {p['version']})
iplug_add_plugin({n}
  SOURCES Plugin.cpp Plugin.h resources/resource.h
  RESOURCES resources/fonts/Roboto-Regular.ttf resources/fonts/Jacquard24-Regular.ttf
  FORMATS ${{GS_FORMATS}})
target_include_directories(_{n}-base INTERFACE "{src.as_posix()}" "{(ROOT / 'core').as_posix()}")
"""); names.append(n)
    print(";".join(names), end="")
if __name__ == "__main__": main()
