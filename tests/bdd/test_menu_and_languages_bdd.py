"""BDD scenarios for the menus, the panels' use of space, and the languages."""
import re
import unicodedata

from bdd_support import REPO_ROOT, glia, home, needs_glia
from test_mouse_bdd import DOWN, open_terminal
import pytest

pytestmark = needs_glia

F9, F10 = "\x1b[20~", "\x1b[21~"
LEFT, RIGHT = "\x1b[D", "\x1b[C"
LOCALES = REPO_ROOT / "data" / "locales"
CODES = ["es", "fr", "de", "zh", "ja"]
ENTRY = re.compile(r'^\{"((?:[^"\\]|\\.)*)", "((?:[^"\\]|\\.)*)"\},$', re.M)

# The items of each menu in the order of the keys, and what shows that each one opened.
MENUS = [
    ("File", [("B", "Browse...", "Browse Files"), ("O", "Load...", "Load Configuration"),
              ("W", "Save", "Save Configuration"), ("F", "Save As...", "Save Configuration"),
              ("U", "Plugins...", "No plugins are installed"), ("X", "Clear...", "- Clear Configuration"),
              ("Q", "Quit", "Leave glia")]),
    ("Work", [("1", "Dashboard", "Getting started"), ("0", "Plan", "Shared Planning Editor"),
              ("J", "Taskbox", "Timeline"), ("Z", "Workflows", "Workflow Template: workflow"),
              ("2", "Workspace", "Workspace Nodes Status"), ("C", "Container", "Container Workspace"),
              ("9", "Diff", "Side-by-Side Diff Viewer"),
              ("$", "Sips", "Completed Sips"), ("@", "VisionLint", "VisionLint Results")]),
    ("Monitor", [("A", "Analytics", "System Health & Performance"), ("!", "Alerts", "Threshold Alerts"),
                 ("3", "Notifications", "Notifications History"), ("4", "Audit Trail", "Session Audit Trail"),
                 ("8", "History", "Command History Search"), ("*", "Benchmarks", "System Benchmarks")]),
    ("Reference", [("5", "Explorer", "Data Tree Explorer"), ("6", "Commands", "Installed Commands"),
                   ("7", "Changelog", "System Changelog"), ("H", "Help", "Keyboard Cheat Sheet"),
                   ("P", "Palette", "Palette Search")]),
    ("Session", [("S", "Settings", "System Settings"), ("I", "Language", "- Language -"),
                 ("T", "Theme", "Theme high-contrast"), ("L", "Lock", "Set session PIN"), ("Q", "Quit", "Leave glia")]),
    ("Macro", [("G", "Load...", "- Load Macro"), ("m", "Record", "REC 0")]),   # the others need a macro
]
ITEMS = [item for _, items in MENUS for item in items]


def catalog(code):
    return dict(ENTRY.findall((LOCALES / f"{code}.inc").read_text()))


def width(text):
    return sum(0 if unicodedata.combining(c) else 2 if unicodedata.east_asian_width(c) in "WF" else 1 for c in text)


# ----------------------------------------------------------------------- menu ---
@pytest.mark.parametrize("key,label,shown", ITEMS)
def test_every_item_opens_with_its_key(open_terminal, key, label, shown):
    t = open_terminal()
    t.send(F10)
    t.wait("Enter opens,")
    t.send(key)
    t.wait(shown)


@pytest.mark.parametrize("menu,position", [(m, i) for m, (_, items) in enumerate(MENUS) for i in range(len(items))])
def test_every_item_opens_with_the_arrows(open_terminal, menu, position):
    t = open_terminal()
    t.send(F10)                              # on Work, which has the open panel
    t.wait("Enter opens,")
    t.send((RIGHT * (menu - 1) if menu else LEFT) + DOWN * position + "\r")
    t.wait(MENUS[menu][1][position][2])


@pytest.mark.parametrize("title,items", MENUS)
def test_each_group_has_a_drop_down_of_its_own(open_terminal, title, items):
    t = open_terminal()
    t.open_menu(title)
    screen = t.wait(f"{items[0][0]}  {items[0][1]}")
    for key, label, _ in items:
        assert any(f"{key}  {label}" in row for row in screen)
    for other, others in MENUS:
        if other != title:
            assert not any(f" {others[1][0]}  {others[1][1]} " in row for row in screen), other
    below = next(row for row in screen[1:] if f"{items[0][0]}  {items[0][1]}" in row)
    assert abs(below.index(f"{items[0][0]}  {items[0][1]}") - screen[0].index(f" {title} ")) <= 3     # under its title


def test_no_key_is_in_two_menus():
    # Quit is in the File menu and the Session menu, and does the same in both.
    keys = [key for key, _, _ in ITEMS if key != "Q"] + ["Q", "M", "K"]
    assert len(keys) == len(set(keys))


def test_a_click_switches_between_the_menus(open_terminal):
    t = open_terminal()
    t.open_menu("File")
    t.wait("O  Load...")
    t.open_menu("Session")
    screen = t.wait("S  Settings")
    assert not any("O  Load..." in row for row in screen)


def test_a_narrow_bar_reaches_every_menu(open_terminal):
    t = open_terminal(rows=20, columns=44)
    t.send(F10)
    t.wait("Enter opens,")
    t.send(RIGHT * 4)
    screen = t.wait("m  Record")
    assert "Macro" in screen[0] and len(screen[0]) <= 44
    t.send(RIGHT)
    assert "File" in t.wait("O  Load...")[0]


@pytest.mark.parametrize("key,label,shown", ITEMS)
def test_every_item_opens_with_a_click(open_terminal, key, label, shown):
    t = open_terminal()
    t.pick(f"{key} {label}")
    t.wait(shown)


@pytest.mark.parametrize("close", ["\x1b", F10, F9, "outside", "button"])
def test_the_menu_closes_without_changing_anything(open_terminal, close):
    t = open_terminal()
    t.send(F9)
    t.wait("Enter opens,")
    if close == "outside":
        t.mouse(0, 20, 90)
    elif close == "button":
        t.open_menu("Work")
    else:
        t.send(close)
    t.wait("F10 opens")
    t.wait("0 actions")


@pytest.mark.parametrize("into,ready", [
    (["C\r"], "Container: "), (["C\r", "1\r"], "Enter accepts"), (["0\r"], "Plan: "), (["0\r", "i\r"], "Editing live"),
    (["9\r", "<\r"], "Enter shows it"), (["V\r"], "(Vim)"), (["P\r"], "Palette Search"), (["E\r"], "Format (md/csv/json)"),
    (["H\r"], "Keyboard Cheat Sheet"),
])
def test_the_menu_opens_from_every_mode(open_terminal, into, ready):
    t = open_terminal()
    for keys in into:
        t.send(keys)
        t.pump(0.4)
    t.wait(ready)
    t.send(F10)
    t.wait("Enter opens,")
    t.send("7")
    t.wait("System Changelog")


def test_an_edit_is_kept_when_the_menu_opens(open_terminal, home):
    t = open_terminal()
    t.send("C\r")
    t.wait("Container: ")
    t.click("1 Container ID")
    t.wait("Esc cancels")
    t.send("box7")
    t.wait("box7")
    t.send(F10)
    t.wait("Enter opens,")
    t.send("1")
    t.wait("Getting started")
    t.pick("C Container")
    t.wait("box7")


def test_a_dialog_has_no_menu(open_terminal):
    t = open_terminal()
    t.send("q\r")
    t.wait("Leave glia")
    t.send(F10)
    t.pump(0.4)
    assert not any("Enter opens," in row for row in t.screen())


# ---------------------------------------------------------------------- space ---
@pytest.mark.parametrize("key", list("1234567890A!S*CH"))
def test_every_panel_reaches_the_bottom_of_the_page(open_terminal, key):
    t = open_terminal(rows=30, columns=120)
    t.send(key + "\r")
    t.pump(0.7)
    screen = t.screen()
    assert len(screen) == 30
    bottom = next(row for row in screen[25:27] if row.lstrip().startswith("+"))     # just above the status bar
    assert bottom.rstrip().endswith("+") and len(bottom.rstrip()) >= 117


def test_dense_mode_gives_each_panel_another_row(open_terminal):
    t = open_terminal(rows=24, columns=120)
    t.send("5\r")
    before = re.search(r"Lines 1-(\d+)", "\n".join(t.wait("Lines 1-")))[1]
    t.send("d\r")
    t.wait(f"Lines 1-{int(before) + 1}")


# ------------------------------------------------------------------ languages ---
@pytest.mark.parametrize("code", CODES)
def test_a_catalog_has_every_text_with_its_positions(code):
    english, translated = catalog("en"), catalog(code)
    assert set(translated) == set(english)
    for key, value in translated.items():
        assert value.strip(), key
        assert set(re.findall(r"\{\d\}", key)) == set(re.findall(r"\{\d\}", value)), key


def test_every_marked_text_is_in_the_catalogs():
    english = catalog("en")
    sources = [REPO_ROOT / "src/app/status_cmd.cpp", REPO_ROOT / "src/app/status_actions.cpp", REPO_ROOT / "src/app/status_tasks.cpp",
               REPO_ROOT / "src/app/status_work.cpp",
               *(REPO_ROOT / "src/app/tui").glob("*.cpp")]
    for source in sources:
        text = source.read_text()
        marked = re.findall(r'\b(?:tr|mark)\(\s*"((?:[^"\\]|\\.)*)"', text)
        for pair in re.findall(r'\btrCount\(\s*"([^"]*)",\s*"([^"]*)"', text):
            marked.extend(pair)
        assert [key for key in marked if key not in english] == [], source.name


@pytest.mark.parametrize("code", CODES)
def test_the_interface_speaks_each_language(open_terminal, code):
    t = open_terminal(rows=30, columns=120, LC_ALL="C.UTF-8")
    t.send(f"lang:{code}\r")
    text = catalog(code)
    screen = t.wait(text["Reference"])
    assert any(text["Commands"] in row for row in screen)
    assert all(width(row) <= 120 for row in screen)


def test_the_choice_is_made_in_the_menu_and_kept(open_terminal, home):
    t = open_terminal(LC_ALL="C.UTF-8")
    t.pick("I Language")
    t.click("( ) es")
    t.wait(catalog("es")["Reference"])
    assert (home / ".glia" / "language").read_text().strip() == "es"
    t.send("q\ry")
    assert t.process.wait(timeout=8) == 0


@pytest.mark.parametrize("saved,environment,expected", [
    (None, {"LC_ALL": "fr_FR.UTF-8"}, "fr"), ("de", {"LC_ALL": "fr_FR.UTF-8"}, "de"),
    ("de", {"GLIA_LANG": "es"}, "es"), (None, {"LC_ALL": "ja_JP.eucJP"}, "en"),
    (None, {"LC_ALL": "pt_BR.UTF-8"}, "en"), ("nonsense", {}, "en"),
])
def test_the_language_is_chosen_in_order(home, saved, environment, expected):
    from test_mouse_bdd import Terminal

    if saved:
        (home / ".glia" / "language").write_text(saved + "\n")
    t = Terminal(home, **environment)
    try:
        t.wait(" " + catalog(expected)["Monitor"] + " ")
    finally:
        t.close()


def test_a_language_can_be_added_without_compiling(home):
    from test_mouse_bdd import Terminal

    (home / ".glia" / "locales").mkdir()
    (home / ".glia" / "locales" / "it.inc").write_text('{"@name", "Italiano"},\n{"Reference", "Consultazione"},\n')
    t = Terminal(home, GLIA_LANG="it")
    try:
        t.wait("Consultazione")
        t.send("S\r")
        t.wait("Italiano")
        t.wait("System Settings")          # what it lacks is in English
    finally:
        t.close()


def test_piped_pages_stay_in_english(home):
    (home / ".glia" / "language").write_text("ja\n")
    out = glia(home, "status", stdin="S\nq\n").stdout
    assert "System Settings" in out and "Time Format:" in out


def test_international_text_is_edited_as_whole_characters(open_terminal, home):
    t = open_terminal(LC_ALL="C.UTF-8")
    t.send("0\r")
    t.wait("Shared Planning Editor")
    t.send("i\r")
    t.wait("Editing live")
    t.send("Zoë 東京😀")
    t.wait("Zoë")
    t.pump(0.3)
    t.send("\x7f\x7f\x13")
    t.wait("Saved")
    t.send("\x1b")
    t.pump(0.5)
    first = (home / ".glia" / "workflow" / "workflow.md").read_bytes().decode("utf-8").splitlines()[0]
    assert first == "Zoë 東# Shared Plan"
