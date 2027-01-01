#!/usr/bin/env python3
"""Turns each plugins/<Name>/ into an iPlug2 project under the build folder. CMake runs this.

Usage: tools/generate.py <output folder>. Prints the plugin names, separated by semicolons.
"""

import functools
import json
import math
import pathlib
import plistlib
import re
import shutil
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
IPLUG_RESOURCES = ROOT / "iPlug2/Examples/IPlugEffect/resources"

# How each kind of plugin is described to Apple ("audio_unit") and to iPlug2 (the rest).
TYPES = {
    "effect": {"audio_unit": "aufx", "plug_type": 0, "channel_io": "1-1 1-2 2-2", "midi_in": 0},
    "instrument": {"audio_unit": "aumu", "plug_type": 1, "channel_io": "0-2", "midi_in": 1},
}

# The window's height in pixels, from top to bottom. core/plugin/Window.h lays it out.
HEADER_HEIGHT = 64
HEADER_GAP = 8
DISPLAY_HEIGHT = 150
DISPLAY_GAP = 14
KNOB_ROW_HEIGHT = 110
KNOBS_PER_ROW = 6
FOOTER_HEIGHT = 26

NAMES_TEMPLATE = """\
#pragma once
// Made by tools/generate.py from artists.json.
namespace names {{
constexpr const char* kShown[] = {{{shown}}};
constexpr const char* kAbout[] = {{{about}}};
constexpr bool kHasArtists = {has_artists};
constexpr const char* kArtistNote = {artist_note};
}}
"""

CONFIG_TEMPLATE = """\
#define PLUG_NAME {quoted_name}
#define PLUG_MFR {quoted_maker}
#define PLUG_VERSION_HEX 0x{version_number:08x}
#define PLUG_VERSION_STR "{version}"
#define PLUG_UNIQUE_ID '{id}'
#define PLUG_MFR_ID '{maker_code}'
#define PLUG_URL_STR {quoted_url}
#define PLUG_EMAIL_STR ""
#define PLUG_COPYRIGHT_STR {quoted_copyright}
#define PLUG_CLASS_NAME GS_{folder}
#define BUNDLE_NAME "{folder}"
#define BUNDLE_MFR "{maker_identifier}"
#define BUNDLE_DOMAIN "com"
#define SHARED_RESOURCES_SUBPATH "{folder}"
#define PLUG_CHANNEL_IO "{channel_io}"
#define PLUG_LATENCY 0
#define PLUG_TYPE {plug_type}
#define PLUG_DOES_MIDI_IN {midi_in}
#define PLUG_DOES_MIDI_OUT 0
#define PLUG_DOES_MPE 0
#define PLUG_DOES_STATE_CHUNKS {catches_notes}
#define PLUG_CATCHES_NOTES {catches_notes}
#define PLUG_HAS_UI 1
#define PLUG_WIDTH 720
#define PLUG_HEIGHT {height}
#define PLUG_FPS 60
#define PLUG_SHARED_RESOURCES 0
#define PLUG_HOST_RESIZE 0
#define PLUG_ACCENT_R {red}
#define PLUG_ACCENT_G {green}
#define PLUG_ACCENT_B {blue}
#define AUV2_ENTRY GS_{folder}_Entry
#define AUV2_ENTRY_STR "GS_{folder}_Entry"
#define AUV2_FACTORY GS_{folder}_Factory
#define AUV2_VIEW_CLASS GS_{folder}_View
#define AUV2_VIEW_CLASS_STR "GS_{folder}_View"
#define APP_NUM_CHANNELS 2
#define APP_N_VECTOR_WAIT 0
#define APP_MULT 1
#define APP_COPY_AUV3 0
#define APP_SIGNAL_VECTOR_SIZE 64
"""

CMAKE_TEMPLATE = """\
project({folder} VERSION {version})
iplug_add_plugin({folder}
  SOURCES Plugin.cpp Plugin.h resources/resource.h
  RESOURCES resources/fonts/Roboto-Regular.ttf resources/fonts/Jacquard24-Regular.ttf
  FORMATS ${{GS_FORMATS}})
target_include_directories(_{folder}-base INTERFACE "{source}" "{core}")
"""


def write_if_changed(path, text):
    """Leaves an unchanged file alone, so that the next build doesn't compile it again."""
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists() or path.read_text() != text:
        path.write_text(text)


def quote(text):
    """Text as a C++ string."""
    return json.dumps(text, ensure_ascii=False)


def quote_all(texts):
    return ", ".join(quote(text) for text in texts)


def read_json(path):
    return json.loads(path.read_text())


def table_text(code, start):
    """The part of a plugin's dsp.h from `start` to the end of that table."""
    text = code[code.index(start) :]
    return text[: text.index("};")]


@functools.cache
def library_headers():
    """The names of iPlug2's headers. One of ours with the same name would be read instead."""
    folders = ("IPlug", "IGraphics", "WDL")
    paths = (path for folder in folders for path in (ROOT / "iPlug2" / folder).rglob("*.h"))
    return {path.name.lower() for path in paths}


def read_preset_names(code):
    return re.findall(r'\{\s*"((?:[^"\\]|\\.)*)"\s*,\s*\{', table_text(code, "kPresets[]"))


def count_params(code):
    return len(re.findall(r"gs::Param::(?:knob|choice|toggle)\(", table_text(code, "kParams[")))


def window_height(param_count):
    knob_rows = math.ceil(param_count / KNOBS_PER_ROW)
    display = DISPLAY_HEIGHT + DISPLAY_GAP
    return HEADER_HEIGHT + HEADER_GAP + display + knob_rows * KNOB_ROW_HEIGHT + FOOTER_HEIGHT


class Plugin:
    """One plugins/<Name>/ folder, and everything the templates need to know about it."""

    def __init__(self, source, brand, artists):
        self.source = source
        self.folder = source.name
        self.meta = read_json(source / "plugin.json")
        self.type = TYPES[self.meta["type"]]
        self.brand = brand
        self.credit = artists.get(self.folder, {})
        self.copyright = f"Copyright {brand['year']} {brand['name']}"

        major, minor, patch = (int(part) for part in self.meta["version"].split("."))
        self.version_number = major << 16 | minor << 8 | patch

        code = (source / "dsp.h").read_text()
        self.presets = read_preset_names(code)
        self.param_count = count_params(code)

    def check(self, taken_ids):
        """Stops the build with a plain message if plugin.json or artists.json is wrong."""
        if not re.fullmatch(r"[A-Za-z][A-Za-z0-9]+", self.folder):
            sys.exit(f"{self.folder}: folder names are letters and digits only")
        id = self.meta["id"]
        if len(id) != 4 or id == id.lower() or id in taken_ids:
            sys.exit(f"{self.folder}: id must be four characters, unique, with a capital")
        unknown = set(self.credit) - set(self.presets)
        if unknown:
            sys.exit(f"{self.folder}: artists.json names presets that do not exist: {unknown}")
        for header in self.source.glob("*.h"):
            if header.name.lower() in library_headers():
                sys.exit(f"{self.folder}: iPlug2 has its own {header.name}, so rename this one")

    def names_header(self):
        return NAMES_TEMPLATE.format(
            shown=quote_all(self.credit.get(preset, preset) for preset in self.presets),
            about=quote_all(preset if preset in self.credit else "" for preset in self.presets),
            has_artists="true" if self.credit else "false",
            artist_note=quote(self.brand["artist_note"]),
        )

    def config_header(self):
        red, green, blue = bytes.fromhex(self.meta["accent"])
        return CONFIG_TEMPLATE.format(
            folder=self.folder,
            quoted_name=quote(self.meta["name"]),
            id=self.meta["id"],
            version=self.meta["version"],
            version_number=self.version_number,
            quoted_maker=quote(self.brand["name"]),
            maker_code=self.brand["code"],
            maker_identifier=self.brand["identifier"],
            quoted_url=quote(self.brand["url"]),
            quoted_copyright=quote(self.copyright),
            channel_io=self.type["channel_io"],
            plug_type=self.type["plug_type"],
            midi_in=self.type["midi_in"],
            catches_notes=int(self.meta.get("catches_notes", False)),
            height=window_height(self.param_count),
            red=red,
            green=green,
            blue=blue,
        )

    def info_plist(self):
        name = self.meta["name"]
        version = self.meta["version"]
        component = {
            "description": self.meta["tagline"],
            "factoryFunction": f"GS_{self.folder}_Factory",
            "manufacturer": self.brand["code"],
            "name": f"{self.brand['name']}: {name}",
            "sandboxSafe": True,
            "subtype": self.meta["id"],
            "type": self.type["audio_unit"],
            "version": self.version_number,
        }
        plist = {
            "AudioComponents": [component],
            "AudioUnit Version": f"0x{self.version_number:08x}",
            "CFBundleDevelopmentRegion": "English",
            "CFBundleExecutable": self.folder,
            "CFBundleGetInfoString": f"{name} {version}, {self.copyright}",
            "CFBundleIdentifier": f"com.{self.brand['identifier']}.audiounit.{self.folder}",
            "CFBundleInfoDictionaryVersion": "6.0",
            "CFBundleName": self.folder,
            "CFBundlePackageType": "BNDL",
            "CFBundleShortVersionString": version,
            "CFBundleSignature": self.meta["id"],
            "CFBundleVersion": version,
            "CSResourcesFileMapped": True,
            "LSMinimumSystemVersion": "11.0",
            "NSPrincipalClass": f"GS_{self.folder}_View",
        }
        return plistlib.dumps(plist).decode()

    def cmake_lists(self):
        return CMAKE_TEMPLATE.format(
            folder=self.folder,
            version=self.meta["version"],
            source=self.source.as_posix(),
            core=(ROOT / "core").as_posix(),
        )

    def write_project(self, project):
        resources = project / "resources"
        write_if_changed(project / "names.h", self.names_header())
        write_if_changed(project / "config.h", self.config_header())
        write_if_changed(resources / f"{self.folder}-AU-Info.plist", self.info_plist())
        for name in ("Plugin.cpp", "Plugin.h", "Window.h", "CaughtNotes.h"):
            write_if_changed(project / name, (ROOT / "core/plugin" / name).read_text())
        for name in ("resource.h", "main.rc", "main.rc_mac_dlg", "main.rc_mac_menu"):
            example = (IPLUG_RESOURCES / name).read_text(errors="replace")
            write_if_changed(resources / name, example.replace("IPlugEffect", self.folder))
        (resources / "fonts").mkdir(parents=True, exist_ok=True)
        for font in ROOT.glob("fonts/*.ttf"):
            shutil.copyfile(font, resources / "fonts" / font.name)
        write_if_changed(project / "CMakeLists.txt", self.cmake_lists())


def main():
    out = pathlib.Path(sys.argv[1])
    brand = read_json(ROOT / "brand.json")
    artists = read_json(ROOT / "artists.json")
    folders = []
    taken_ids = set()
    for path in sorted(ROOT.glob("plugins/*/plugin.json")):
        plugin = Plugin(path.parent, brand, artists)
        plugin.check(taken_ids)
        taken_ids.add(plugin.meta["id"])
        plugin.write_project(out / plugin.folder)
        folders.append(plugin.folder)
    print(";".join(folders), end="")


if __name__ == "__main__":
    main()
