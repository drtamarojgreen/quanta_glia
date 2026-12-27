"""BDD scenarios for color themes and for leaving prompts."""
import itertools
import re

from bdd_support import glia, home, needs_glia
from test_mouse_bdd import DOWN, LEFT, RIGHT, open_terminal
import pytest

pytestmark = needs_glia

THEMES = ["default", "high-contrast", "colorblind-safe", "light", "monochrome", "ocean", "sunset"]


# ------------------------------------------------------------ leaving prompts ---
@pytest.mark.parametrize("answer", ["", "md\r"])
def test_export_prompts_can_be_left_through_the_bar(open_terminal, home, answer):
    t = open_terminal()
    t.send("E\r")
    t.wait("Format (md/csv/json):")
    t.send(answer)
    t.wait("Enter filename" if answer else "Format")
    t.pick("9 Diff")
    t.wait("Side-by-Side Diff Viewer")
    t.wait("Glia:")
    t.send("E\r")
    t.wait("Format (md/csv/json):")
    t.send(LEFT)                              # opens the menu on Diff
    t.wait("Help: View a file")
    t.send(RIGHT + DOWN * 4)                  # History, in the next menu
    t.wait("Help: Commands entered")
    t.send("\r")
    t.wait("Command History Search")
    assert not list(home.glob("glia_export_*"))


def test_escape_cancels_an_export(open_terminal, home):
    t = open_terminal(rows=80)
    t.send("E\r")
    t.wait("Format (md/csv/json):")
    t.send("\x1b")
    t.wait("Glia:")
    t.send("E\r")
    t.wait("Format (md/csv/json):")
    t.send("\r")                              # blank is still an answer
    t.wait("Enter filename")
    t.send("\r")
    t.wait("Exported view to")
    assert len(list(home.glob("glia_export_*"))) == 1


# --------------------------------------------------------------------- themes ---
def test_themes_are_listed_and_picked_in_the_settings(open_terminal, home):
    t = open_terminal(columns=120)
    t.pick("S Settings")
    for name in THEMES:
        t.wait(f") {name} ")
    t.wait("(*) default")
    t.click("( ) ocean")
    t.wait("(*) ocean")
    assert "\x1b[1;38;5;16;48;5;80m Session " in t.last()[0]
    t.pick("Q Quit")
    t.click("y Quit")
    assert t.process.wait(timeout=8) == 0
    again = open_terminal(columns=120)
    again.pick("S Settings")
    again.wait("(*) ocean")


def test_the_bar_changes_the_theme_without_leaving_the_page(open_terminal):
    t = open_terminal(columns=140)
    t.pick("C Container")
    t.wait("- Container Workspace -")
    t.pick("T Theme")
    t.wait("Theme high-contrast")
    t.wait("- Container Workspace -")


def test_an_unknown_theme_is_reported(home):
    out = glia(home, "status", stdin="theme:nope\nq\n").stdout
    assert "No such theme: nope" in out and "Theme: default" in out
    assert "Theme: sunset" in glia(home, "status", stdin="theme:sunset\nq\n").stdout


def test_monochrome_uses_no_colors(open_terminal):
    t = open_terminal(rows=80, columns=160)
    t.send("theme:monochrome\r")
    t.wait("Theme switched to monochrome")
    codes = {code for sgr in re.findall(r"\x1b\[([\d;]*)m", t.last()[0]) for code in sgr.split(";")}
    assert codes <= {"0", "1", "2", "4", "7"}


def test_monochrome_works_in_utf8_and_persists_across_restart(open_terminal, home):
    t = open_terminal(rows=40, columns=100, LC_ALL="C.UTF-8")
    t.send("theme:monochrome\r")
    t.wait("Theme monochrome")
    t.pick("Q Quit")
    t.click("y Quit")
    assert t.process.wait(timeout=8) == 0
    assert '"tui_theme": "monochrome"' in (home / "state.json").read_text()

    again = open_terminal(rows=40, columns=100, LC_ALL="C.UTF-8")
    again.wait("Theme monochrome")
    again.wait("Rules")


# The 16 basic colors as xterm draws them. Terminals vary.
BASIC = [(0, 0, 0), (205, 0, 0), (0, 205, 0), (205, 205, 0), (0, 0, 238), (205, 0, 205), (0, 205, 205), (229, 229, 229)]
# Machado et al. 2009, for complete protanopia and deuteranopia, on linear RGB.
BLINDNESS = {
    "protanopia": ((0.152286, 1.052583, -0.204868), (0.114503, 0.786281, 0.099216), (-0.003882, -0.048116, 1.051998)),
    "deuteranopia": ((0.367322, 0.860646, -0.227968), (0.280085, 0.672501, 0.047413), (-0.011820, 0.042940, 0.968881)),
    "none": ((1, 0, 0), (0, 1, 0), (0, 0, 1)),
}


def indexed(n):
    if n < 8:
        return BASIC[n]
    if n >= 232:
        return (8 + 10 * (n - 232),) * 3
    n -= 16
    return tuple(55 + 40 * v if v else 0 for v in (n // 36, n // 6 % 6, n % 6))


def colors(sgr, background):
    codes, text, behind = [int(c) for c in sgr.split(";")], None, background
    while codes:
        code = codes.pop(0)
        if code in (38, 48):
            value = indexed(codes[1])
            codes = codes[2:]
            text, behind = (value, behind) if code == 38 else (text, value)
        elif 30 <= code < 38:
            text = BASIC[code - 30]
        elif 40 <= code < 48:
            behind = BASIC[code - 40]
    return text, behind


def linear(rgb):
    return [c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4 for c in (v / 255 for v in rgb)]


def contrast(a, b):
    light, dark = sorted((sum(k * c for k, c in zip((0.2126, 0.7152, 0.0722), linear(x))) for x in (a, b)), reverse=True)
    return (light + 0.05) / (dark + 0.05)


def lab(rgb, matrix):
    r, g, b = [min(1, max(0, sum(k * c for k, c in zip(row, linear(rgb))))) for row in matrix]
    xyz = ((0.4124 * r + 0.3576 * g + 0.1805 * b) / 0.9505, 0.2126 * r + 0.7152 * g + 0.0722 * b,
           (0.0193 * r + 0.1192 * g + 0.9505 * b) / 1.089)
    x, y, z = [v ** (1 / 3) if v > 0.008856 else 7.787 * v + 16 / 116 for v in xyz]
    return 116 * y - 16, 500 * (x - y), 200 * (y - z)


@pytest.mark.parametrize("name", [n for n in THEMES if n != "monochrome"])
def test_theme_colors_are_readable_and_told_apart_with_color_blindness(home, name):
    out = glia(home, "status", stdin="S\nq\n").stdout
    row = next(line for line in out.split("\n") if f") {name} " in line)
    samples = {text.strip(): sgr for sgr, text in re.findall(r"\x1b\[([\d;]+)m([^\x1b]+)\x1b\[0m", row)}
    background = (255, 255, 255) if name == "light" else (0, 0, 0)
    for label, sgr in samples.items():
        assert contrast(*colors(sgr, background)) >= 4.5, label
    for kind, matrix in BLINDNESS.items():
        for a, b in itertools.combinations(("success", "warning", "error"), 2):
            first, second = (lab(colors(samples[x], background)[0], matrix) for x in (a, b))
            distance = sum((p - q) ** 2 for p, q in zip(first, second)) ** 0.5
            assert distance >= 20, f"{a} and {b} with {kind}: {distance:.0f}"
