#!/usr/bin/env python3
"""Clicks every menu and switch in every plugin's window, and fails if one does not change.

Usage: tools/window_check.py [Name ...]. Builds the Linux windows first. Needs cmake, ninja, xvfb,
xdotool, ffmpeg and GTK 3. It checks what the window shows, not what you would hear.
"""

import json
import os
import pathlib
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor

import numpy as np
from demos import build_renderer

ROOT = pathlib.Path(__file__).resolve().parent.parent
WINDOWS = ROOT / "build/out"
SCREEN_WIDTH, SCREEN_HEIGHT = 1000, 1000

# These match the sizes in core/plugin/Window.h. The Linux window has a menu bar above ours.
MENU_BAR = 17
WINDOW_WIDTH = 720
EDGE = 24
CONTROLS_TOP = 72 + 150 + 14
ROW_HEIGHT = 110
PILL_MIDDLE = 34
PILL_WIDTH, PILL_HEIGHT = 90, 26
CONTROLS_PER_ROW = 6

AUDIO_SETTINGS_OK = (94, 44)  # where the window that opens first has its OK button
MOST_KEY_PRESSES = 3  # the first press can land on the choice that is already made


class Desktop:
    """A screen nobody sees, with one plugin's window on it."""

    def __init__(self, name, number):
        size = f"{SCREEN_WIDTH}x{SCREEN_HEIGHT}x24"
        quiet = {"stdout": subprocess.DEVNULL, "stderr": subprocess.DEVNULL}
        self.env = {**os.environ, "DISPLAY": f":{number}"}
        self.screen = subprocess.Popen(["Xvfb", f":{number}", "-screen", "0", size], **quiet)
        time.sleep(1)
        self.app = subprocess.Popen([WINDOWS / name], cwd=WINDOWS, env=self.env, **quiet)
        time.sleep(3)
        self.click(*AUDIO_SETTINGS_OK)
        time.sleep(1.5)
        self.left, self.top = self.find_window()

    def close(self):
        self.app.kill()
        self.screen.kill()

    def xdotool(self, *words):
        command = ["xdotool", *map(str, words)]
        return subprocess.run(command, env=self.env, capture_output=True, text=True).stdout

    def click(self, x, y):
        self.xdotool("mousemove", x, y, "sleep", 0.1, "mousedown", 1, "sleep", 0.1, "mouseup", 1)
        time.sleep(0.5)

    def picture(self):
        command = ["ffmpeg", "-v", "error", "-f", "x11grab", "-draw_mouse", "0"]
        command += ["-video_size", f"{SCREEN_WIDTH}x{SCREEN_HEIGHT}", "-i", self.env["DISPLAY"]]
        command += ["-frames:v", "1", "-f", "rawvideo", "-pix_fmt", "gray", "-"]
        raw = subprocess.run(command, capture_output=True, check=True).stdout
        return np.frombuffer(raw, np.uint8).reshape(SCREEN_HEIGHT, SCREEN_WIDTH)

    def find_window(self):
        """The corner of the plugin's window, which is the only thing that is not black."""
        rows, columns = np.nonzero(self.picture() > 100)
        if len(rows) == 0 or np.ptp(columns) < WINDOW_WIDTH - 2:
            raise RuntimeError("the window did not open")
        return int(columns.min()), int(rows.min()) + MENU_BAR

    def middle_of(self, control):
        column, row = control % CONTROLS_PER_ROW, control // CONTROLS_PER_ROW
        width = (WINDOW_WIDTH - 2 * EDGE) / CONTROLS_PER_ROW
        x = self.left + EDGE + (column + 0.5) * width
        return int(x), self.top + CONTROLS_TOP + row * ROW_HEIGHT + PILL_MIDDLE

    def pill(self, control):
        """What the control shows, as pixels, with the mouse out of the way."""
        self.xdotool("mousemove", 2, 2)
        time.sleep(0.3)
        x, y = self.middle_of(control)
        rows = slice(y - PILL_HEIGHT // 2, y + PILL_HEIGHT // 2)
        return self.picture()[rows, x - PILL_WIDTH // 2 : x + PILL_WIDTH // 2]

    def can_change(self, control, has_menu):
        before = self.pill(control)
        for presses in range(1, MOST_KEY_PRESSES + 1):
            self.click(*self.middle_of(control))
            if has_menu:
                self.xdotool("key", *["Down"] * presses, "Return")
                time.sleep(0.4)
            if not np.array_equal(before, self.pill(control)):
                return True
            if not has_menu:
                return False
        return False


def build_windows(names):
    subprocess.run(["cmake", "-G", "Ninja", "-B", "build", "."], cwd=ROOT, check=True)
    targets = [f"{name}-app" for name in names]
    subprocess.run(["ninja", "-C", "build", *targets], cwd=ROOT, check=True)


def params_of(name):
    with tempfile.TemporaryDirectory() as work:
        render = pathlib.Path(work) / "render"
        build_renderer(ROOT / "plugins" / name, render)
        info = subprocess.run([render, "info"], capture_output=True, check=True).stdout
    return json.loads(info)["params"]


def stuck_controls(name, number):
    """The names of the menus and switches that did not change, and how many were tried."""
    params = params_of(name)
    desktop = Desktop(name, number)
    try:
        tried = [i for i, param in enumerate(params) if param["kind"] != "knob"]
        stuck = [
            params[i]["name"]
            for i in tried
            if not desktop.can_change(i, has_menu=params[i]["kind"] == "choice")
        ]
    finally:
        desktop.close()
    return stuck, len(tried)


def main():
    names = sys.argv[1:] or sorted(path.name for path in (ROOT / "plugins").iterdir())
    build_windows(names)
    first_screen = 200
    with ThreadPoolExecutor(3) as pool:
        results = list(pool.map(stuck_controls, names, range(first_screen, 300)))
    for name, (stuck, tried) in zip(names, results, strict=True):
        print(f"{'FAIL' if stuck else 'ok  '} {name}: {tried} menus and switches", *stuck, sep="  ")
    return 1 if any(stuck for stuck, _ in results) else 0


if __name__ == "__main__":
    sys.exit(main())
