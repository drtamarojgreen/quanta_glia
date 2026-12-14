"""BDD scenarios for color themes, for leaving prompts, and for pages that follow the terminal's width."""
import itertools
import os
import re
import signal

from bdd_support import glia, home, needs_glia
from test_mouse_bdd import LEFT, RIGHT, open_terminal
import pytest

pytestmark = needs_glia

THEMES = ["default", "high-contrast", "colorblind-safe", "light", "monochrome", "ocean", "sunset"]


# ------------------------------------------------------------ leaving prompts ---
def test_the_tenant_page_does_not_hold_on_to_the_session(open_terminal):
    t = open_terminal()
    t.click("t Tenant")
    t.wait("Current tenant: default")
    t.click("9 Diff")
    t.wait("Side-by-Side Diff Viewer")
    t.click("t Tenant")
    t.wait("Current tenant: default")
    t.send(RIGHT + "\r")                      # the keyboard can leave as well
    t.wait("Command History Search")
    t.click("t Tenant")
    t.wait("Current tenant: default")
    t.send("9\r")
    t.wait("Side-by-Side Diff Viewer")


def test_the_tenant_is_typed_into_its_field(open_terminal):
    t = open_terminal()
    t.click("t Tenant")
    t.click("Switch to ")
    t.wait("Enter switches")
    t.send("acme")
    screen = t.wait("Switch to   acme")
    row = next(i for i, line in enumerate(screen) if "Switch to   acme" in line)
    assert t.cursor() == (row, screen[row].index("acme") + 4)
    t.send("\r")
    t.wait("Current tenant: acme")


@pytest.mark.parametrize("start", ["click", "t\r"])
def test_the_bar_works_while_a_tenant_is_being_typed(open_terminal, start):
    t = open_terminal()
    if start == "click":
        t.click("t Tenant")
        t.click("Switch to ")
    else:
        t.send(start)
    t.wait("Enter switches")
    t.send("half")
    t.wait("Switch to   half")
    t.click("S Settings")
    t.wait("System Settings")
    t.click("t Tenant")
    t.wait("Current tenant: default")         # an unfinished name doesn't switch


def test_escape_or_blank_keeps_the_tenant(open_terminal, home):
    t = open_terminal()
    for keys in ("acme\x1b", "\r"):
        t.send("t\r")
        t.wait("Enter switches")
        t.send(keys)
        t.wait("Glia:")
        t.wait("Current tenant: default")
    assert "Current tenant: default" in glia(home, "status", stdin="t\n\nq\n").stdout


@pytest.mark.parametrize("answer", ["", "md\r"])
def test_export_prompts_can_be_left_through_the_bar(open_terminal, home, answer):
    t = open_terminal()
    t.send("E\r")
    t.wait("Format (md/csv/json):")
    t.send(answer)
    t.wait("Enter filename" if answer else "Format")
    t.click("9 Diff")
    t.wait("Side-by-Side Diff Viewer")
    t.wait("Glia:")
    t.send("E\r")
    t.wait("Format (md/csv/json):")
    t.send(LEFT)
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


# ---------------------------------------------------------------------- width ---
def test_the_diff_follows_the_width_of_the_terminal(open_terminal):
    t = open_terminal(columns=80)
    t.click("9 Diff")
    t.wait("Side-by-Side Diff Viewer")

    def sides():
        """Where the line numbers of the two sides are."""
        row = next(row for row in t.screen() if "void main" in row)
        return row.index(" 1 ") + 1, row.rindex(" 1 ") + 1
    assert sides() == (4, 43)
    for columns in (180, 60, 121):
        t.resize(40, columns)
        os.kill(t.process.pid, signal.SIGWINCH)
        expected = (4, 4 + (columns - 4 - 2) // 2 + 2)
        for _ in range(100):
            if sides() == expected:
                break
            t.pump(0.05)
        assert sides() == expected


def test_the_diff_has_line_numbers_instead_of_pipes(open_terminal, home):
    t = open_terminal(LC_ALL="C.UTF-8")
    t.click("9 Diff")
    screen = t.wait("Side-by-Side Diff Viewer")
    page = screen[next(i for i, row in enumerate(screen) if "Original" in row):-5]
    assert re.fullmatch(r" +1  - void main\(\) \{ +1  \+ int main\(\) \{ *", page[1])
    assert re.fullmatch(r" +2  -   return; +2  \+   return 0; *", page[2])
    assert not any(mark in row for row in page for mark in "|│┼")
    out = glia(home, "status", stdin="9\nq\n").stdout
    assert re.search(r"1 \x1b\[0m\x1b\[[\d;]+m - void main", out)


# --------------------------------------------------------------------- themes ---
def test_themes_are_listed_and_picked_in_the_settings(open_terminal, home):
    t = open_terminal(columns=120)
    t.click("S Settings")
    for name in THEMES:
        t.wait(f") {name} ")
    t.wait("(*) default")
    t.click("( ) ocean")
    t.wait("(*) ocean")
    assert "\x1b[1;38;5;16;48;5;80m S Settings " in t.last()[0]
    t.click("Q Quit")
    t.click("y Quit")
    assert t.process.wait(timeout=8) == 0
    again = open_terminal(columns=120)
    again.click("S Settings")
    again.wait("(*) ocean")


def test_the_bar_changes_the_theme_without_leaving_the_page(open_terminal):
    t = open_terminal(columns=140)
    t.click("C Container")
    t.wait("- Container Workspace -")
    t.click("T Theme")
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
