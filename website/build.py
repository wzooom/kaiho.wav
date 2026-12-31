"""Makes the copy of the site that Cloudflare Pages serves: python3 build.py <website dir> <out dir>

Stops with an error if anything the page needs is missing, so a broken site is never put online."""

import json
import re
import shutil
import sys
from pathlib import Path

FILES = ("404.html", "_headers", "demos.js", "instruments.js", "downloads.js", "pkg.js")
FOLDERS = ("css", "js", "instruments")

DESCRIPTION = "Free, open-source Audio Units for GarageBand. Hear each one off, then on."
STAR_ICON = (
    "data:image/svg+xml,"
    "%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 16 16'%3E"
    "%3Cpath fill='%23b34fb0' d='M8 0l2 6 6 2-6 2-2 6-2-6-6-2 6-2z'/%3E%3C/svg%3E"
)
HEAD_TAGS = f"""<meta name="description" content="{DESCRIPTION}">
    <meta property="og:title" content="kaiho.wav">
    <meta property="og:description" content="{DESCRIPTION}">
    <link rel="icon" href="{STAR_ICON}">"""

SMALLEST_DOWNLOAD_BYTES = 1000
CLOUDFLARE_LARGEST_FILE_BYTES = 25 * 2**20


def require(condition, problem):
    if not condition:
        sys.exit(f"Not built: {problem}")


def build_page(source, out):
    """Swaps the description for claude.ai previews for the one search engines and links need."""
    html = (source / "index.html").read_text()
    html, replaced = re.subn(r'<meta\s+name="claude:search"[^>]*>', HEAD_TAGS, html)
    require(replaced == 1, "index.html needs exactly one claude:search tag")
    # Scripts import each other, so without these the browser finds them one step at a time.
    preloads = [
        f'    <link rel="modulepreload" href="{script.relative_to(source).as_posix()}">\n'
        for script in sorted((source / "js").rglob("*.js"))
    ]
    require("  </head>" in html, "index.html has no </head>")
    html = html.replace("  </head>", "".join(preloads) + "  </head>", 1)
    (out / "index.html").write_text(html)


def copy_files(source, out):
    for name in FILES:
        shutil.copyfile(source / name, out / name)
    for name in FOLDERS:
        shutil.copytree(source / name, out / name, dirs_exist_ok=True)
    if (source / "downloads").is_dir():
        shutil.copytree(source / "downloads", out / "downloads", dirs_exist_ok=True)


def copy_clips(source, out):
    """Copies only the clips the page plays, and returns how many there are."""
    clips = set(re.findall(r"[\w-]+\.mp3", (source / "demos.js").read_text()))
    require(clips, "demos.js lists no clips")
    (out / "audio").mkdir(exist_ok=True)
    for clip in clips:
        shutil.copyfile(source / "audio" / clip, out / "audio" / clip)
    return len(clips)


def check_instruments(out):
    for name in re.findall(r'"file":"([\w-]+)"', (out / "instruments.js").read_text()):
        check_size(out / "instruments" / f"{name}.wasm")


def read_value(script):
    """The JSON value a data script assigns, such as `const DEMOS = [...];`."""
    match = re.search(r"const \w+ ?= ?([\[{].*[\]}]);?\s*$", script.read_text(), re.DOTALL)
    require(match, f"{script} is not `const NAME = <JSON>;`")
    return json.loads(match[1])


def check_downloads(out):
    downloads = read_value(out / "downloads.js")
    plugins = {plugin["name"] for plugin in read_value(out / "demos.js")}
    require(
        not downloads or set(downloads) == plugins,
        "downloads.js must list every plugin on the page, or none",
    )
    for name, part in downloads.items():
        require(part["mb"] > 0, f"downloads.js gives no size for {name}")
        check_size(out / "downloads" / part["file"])


def check_size(path):
    is_there = path.is_file() and path.stat().st_size > SMALLEST_DOWNLOAD_BYTES
    require(is_there, f"{path} is missing or empty")


def check_scripts(out):
    """Checks that every file a script imports, or the page links to, was copied."""
    for script in (out / "js").rglob("*.js"):
        for path in re.findall(r"from '(\.[^']+)'", script.read_text()):
            require((script.parent / path).is_file(), f"{script} imports {path}, which is missing")
    page = (out / "index.html").read_text()
    for path in re.findall(r'(?:href|src)="([\w./-]+)"', page):
        require((out / path).is_file(), f"index.html uses {path}, which is missing")


def check_file_sizes(out):
    files = [path for path in out.rglob("*") if path.is_file()]
    too_big = [path.name for path in files if path.stat().st_size > CLOUDFLARE_LARGEST_FILE_BYTES]
    require(not too_big, f"Cloudflare only takes files up to 25 MiB: {too_big}")


def main():
    source, out = map(Path, sys.argv[1:3])
    out.mkdir(parents=True, exist_ok=True)
    build_page(source, out)
    copy_files(source, out)
    clip_count = copy_clips(source, out)
    check_scripts(out)
    check_instruments(out)
    check_downloads(out)
    check_file_sizes(out)
    print(clip_count, "clips, ready in", out)


if __name__ == "__main__":
    main()
