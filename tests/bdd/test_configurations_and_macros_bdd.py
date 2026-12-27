"""BDD scenarios for the File and Macro menus: configurations, macros, and what neither may do."""
import os
import re
import stat
import time

from bdd_support import glia, home, needs_glia
from test_container_editing_bdd import open_page, value_under, wait_value
from test_mouse_bdd import DOWN, UP, Terminal, open_terminal
import pytest

pytestmark = needs_glia

F10 = "\x1b[21~"
ESC = "\x1b"
CTRL_U = "\x15"
CONFIG = """# Glia configuration
container_id: "box9"
repository_url: "https://example.com/org/proj.git"
commit_hash: "abcd1234"
copy_path: "proj/out"
theme: "ocean"
time_format: "relative"
time_zone: "utc"
dense_mode: "on"
"""


def configurations(home):
    return home / ".glia" / "configurations"


def macros(home):
    return home / ".glia" / "macros"


def menu(t, key, shown=None):
    t.send(F10)
    t.wait("Enter opens,")
    t.send(key)
    if shown:
        t.wait(shown)


def save_as(t, key, name, done="saved:"):
    menu(t, key, "Enter Save")
    t.send(CTRL_U + name + "\r")
    if done:
        settle(t, done)


def settle(t, text, timeout=15):
    """Waits for text anywhere in what is drawn, as a notification can be wrapped or cut."""
    end = time.time() + timeout
    words = text.split()[0]
    while time.time() < end:
        t.pump(0.05)
        if any(words in row for row in t.screen()):
            return t.screen()
    raise AssertionError(f"{text!r} is not on the screen:\n" + "\n".join(t.screen()))


def eventually(check, t, timeout=15):
    end = time.time() + timeout
    while time.time() < end:
        t.pump(0.05)
        if check():
            return
    raise AssertionError("\n".join(t.screen()))


def quiet(t, seconds):
    """Gives glia the time to do what it mustn't. One pump returns at the first output."""
    end = time.time() + seconds
    while time.time() < end:
        t.pump(0.05)


def plan_text(home):
    path = home / ".glia" / "workflow" / "workflow.md"
    return path.read_text() if path.exists() else ""


def load(t, key):
    menu(t, key, "Enter Load")
    t.send("\r")                              # the first in the list


def store_macro(home, *steps, lead=0, name="given"):
    macros(home).mkdir(parents=True, exist_ok=True)
    lines = ["# Glia macro 1", f"# lead {lead}"] + ["\t".join(str(part) for part in step) for step in steps]
    (macros(home) / f"{name}.macro").write_text("\n".join(lines) + "\n")


def load_and_play(t):
    load(t, "G")
    settle(t, "loaded:")
    menu(t, "M", "loaded macro has")


# ------------------------------------------------------------- configurations ---
def test_a_configuration_is_saved_with_the_fields_and_settings(open_terminal, home):
    t = open_page(open_terminal, columns=140)
    t.click("1 Container ID")
    t.send("box1\r")
    wait_value(t, "1 Container ID", "box1")
    save_as(t, "W", "work")
    saved = (configurations(home) / "work.yaml").read_text()
    assert 'container_id: "box1"' in saved and 'theme: "default"' in saved and 'dense_mode: "off"' in saved
    assert stat.S_IMODE((configurations(home) / "work.yaml").stat().st_mode) == 0o600
    t.wait("Config: saved")
    t.wait("Container: ")                     # and the page is still open


def test_save_writes_to_the_open_configuration_without_asking(open_terminal, home):
    t = open_page(open_terminal, columns=140)
    save_as(t, "W", "work")
    t.click("1 Container ID")
    t.send("box2\r")
    wait_value(t, "1 Container ID", "box2")
    menu(t, "W")
    eventually(lambda: "box2" in (configurations(home) / "work.yaml").read_text(), t)
    assert not any("Name or path" in row for row in t.screen())


def test_save_as_keeps_the_first_file(open_terminal, home):
    t = open_terminal(columns=140)
    save_as(t, "W", "one")
    save_as(t, "F", "two")
    eventually(lambda: (configurations(home) / "two.yaml").exists(), t)
    assert (configurations(home) / "one.yaml").exists()


def test_a_path_saves_where_it_says(open_terminal, home):
    t = open_terminal(columns=140)
    save_as(t, "W", f"{home}/team.yaml")
    assert (home / "team.yaml").read_text().startswith("# Glia configuration")


def test_a_relative_path_starts_at_the_folder_that_is_shown(open_terminal, home):
    (configurations(home) / "old").mkdir(parents=True)
    t = open_terminal(columns=140)
    save_as(t, "W", "./old/team")
    assert (configurations(home) / "old" / "team.yaml").exists()


@pytest.mark.parametrize("answer,replaced", [("n", False), ("y", True)])
def test_replacing_another_configuration_asks(open_terminal, home, answer, replaced):
    configurations(home).mkdir()
    (configurations(home) / "other.yaml").write_text(CONFIG)
    t = open_terminal(columns=140)
    save_as(t, "W", "other", done=None)
    t.wait("Replace this file?")
    t.send(answer)
    quiet(t, 0.8)
    assert ('theme: "default"' in (configurations(home) / "other.yaml").read_text()) == replaced


@pytest.mark.parametrize("text", ["keymap: Z=quit\n", "#!/bin/sh\necho mine\n", ""])
def test_another_kind_of_file_is_never_replaced(open_terminal, home, text):
    (home / "config.yaml").write_text(text)
    t = open_terminal(columns=140)
    save_as(t, "W", f"{home}/config.yaml", done=None)
    t.wait("isn't a Glia configuration")
    assert not any("y Replace" in row for row in t.screen())
    assert (home / "config.yaml").read_text() == text


def test_loading_restores_the_fields_and_settings(open_terminal, home):
    configurations(home).mkdir()
    (configurations(home) / "sea.yaml").write_text(CONFIG)
    t = open_page(open_terminal, columns=140)
    load(t, "O")
    t.wait("Theme ocean")
    assert value_under(t, "1 Container ID") == "box9"
    assert value_under(t, "4 Path") == "proj/out"
    t.send("q\r")
    t.wait("Glia: ")
    t.send("S\r")
    for shown in ("RELATIVE", "UTC"):
        t.wait(shown)
    assert any(re.search(r"Dense Mode +ON", row) for row in t.screen())


def test_the_file_of_this_directory_is_listed(open_terminal, home):
    (home / "glia_container.yaml").write_text('container_id: "local"\n')
    t = open_page(open_terminal, columns=140)
    t.click("1 Container ID")
    t.send(CTRL_U + "\r")
    menu(t, "O", "Enter Load")
    t.send("\r")                              # with none saved, the browser starts on it
    t.wait("Container: ")
    wait_value(t, "1 Container ID", "local")


def test_a_typed_path_loads(open_terminal, home):
    (home / "team.yaml").write_text(CONFIG)
    t = open_terminal(columns=140)
    menu(t, "O", "Enter Load")
    t.send(f"{home}/team.yaml\r")
    t.wait("Theme ocean")


@pytest.mark.parametrize("answer,value", [("n", "mine"), ("y", "box9")])
def test_loading_asks_before_unsaved_fields_are_replaced(open_terminal, home, answer, value):
    configurations(home).mkdir()
    (configurations(home) / "sea.yaml").write_text(CONFIG)
    t = open_page(open_terminal, columns=140)
    t.click("1 Container ID")
    t.send("mine\r")
    wait_value(t, "1 Container ID", "mine")
    load(t, "O")
    t.wait("Replace them?")
    t.send(answer)
    t.wait("Container: ")
    wait_value(t, "1 Container ID", value)


@pytest.mark.parametrize("bad", [
    CONFIG.replace('"ocean"', '"no-such-theme"'), CONFIG.replace('"utc"', '"mars"'), CONFIG.replace('"box9"', '"box\x1b[31m"'),
    CONFIG.replace('"box9"', '"open'), CONFIG.replace('"box9"', '"box‮9"'), "something: else\n",
    "# Glia configuration\n", CONFIG + "#" * 70000,
])
def test_a_bad_configuration_changes_nothing(open_terminal, home, bad):
    configurations(home).mkdir()
    (configurations(home) / "bad.yaml").write_text(bad)
    t = open_page(open_terminal, columns=140)
    load(t, "O")
    t.wait("n Close")
    t.send("\r")
    t.wait("Container: ")
    assert value_under(t, "1 Container ID") == "(empty)"
    t.wait("Theme default")


def test_clear_asks_and_then_restores_the_defaults(open_terminal, home):
    configurations(home).mkdir()
    (configurations(home) / "sea.yaml").write_text(CONFIG)
    t = open_page(open_terminal, columns=140)
    load(t, "O")
    t.wait("Theme ocean")
    menu(t, "X", "Saved files are not changed.")
    t.send("\r")                              # Cancel is highlighted
    t.wait("Container: ")
    assert value_under(t, "1 Container ID") == "box9"
    menu(t, "X", "Saved files are not changed.")
    t.send("y")
    t.wait("Theme default")
    wait_value(t, "1 Container ID", "(empty)")
    t.wait("Config: none")
    assert (configurations(home) / "sea.yaml").read_text() == CONFIG
    menu(t, "W", "Enter Save")                # and the file is no longer the open one


def test_escape_leaves_the_name_without_saving(open_terminal, home):
    t = open_terminal()
    menu(t, "W", "Enter Save")
    t.send("work" + ESC)
    t.wait("Glia: ")
    assert not configurations(home).exists()


@pytest.mark.parametrize("name", [".hidden", "a:b", "what?"])
def test_an_unusable_name_isnt_saved(open_terminal, home, name):
    t = open_terminal()
    menu(t, "W", "Enter Save")
    t.send(name + "\r")
    t.wait("can't be used")
    assert not configurations(home).exists()


def test_a_saved_configuration_isnt_called_unsaved_when_quitting(open_terminal, home):
    t = open_page(open_terminal, columns=140)
    t.click("1 Container ID")
    t.send("box1\r")
    wait_value(t, "1 Container ID", "box1")
    save_as(t, "W", "work")
    menu(t, "Q", "Leave glia")
    assert not any("aren't saved" in row for row in t.screen())


def test_save_config_doesnt_follow_a_planted_link(home):
    (home / "victim").write_text("keep me\n")
    (home / "glia_container.yaml.tmp").symlink_to(home / "victim")
    out = glia(home, "status", stdin="C\nW\nq\nq\n").stdout
    assert "Saved glia_container.yaml" in out
    assert (home / "victim").read_text() == "keep me\n"
    assert not (home / "glia_container.yaml").is_symlink()


def test_saving_doesnt_follow_a_planted_link(open_terminal, home):
    (home / "victim").write_text("keep me\n")
    (home / "team.yaml.tmp").symlink_to(home / "victim")
    t = open_terminal(columns=140)
    save_as(t, "W", f"{home}/team.yaml")
    assert (home / "victim").read_text() == "keep me\n"
    assert not (home / "team.yaml").is_symlink()


def test_loading_a_pipe_doesnt_hang(open_terminal, home):
    os.mkfifo(home / "pipe")
    t = open_terminal(columns=140)
    menu(t, "O", "Enter Load")
    t.send(f"{home}/pipe\r")
    t.wait("This isn't a regular file")


# --------------------------------------------------------------------- macros ---
def test_the_bar_shows_the_recording_and_the_item_stops_it(open_terminal):
    t = open_terminal(columns=140)
    menu(t, "m", "REC 0")
    t.send("5\r")
    t.wait("REC 1")
    t.open_menu("Macro")
    t.click("m  Stop Recording")
    eventually(lambda: "REC" not in t.screen()[0], t)


def test_play_and_save_wait_for_a_macro(open_terminal):
    t = open_terminal()
    t.open_menu("Macro")
    t.wait("m  Record")
    t.send(DOWN * 2)
    t.wait("There is no macro yet")
    t.send("\r")
    quiet(t, 0.4)
    assert any("M  Play" in row for row in t.screen())


def test_a_macro_plays_across_panels_from_where_it_started(open_terminal):
    t = open_terminal(columns=140)
    t.send("7\r")
    t.wait("System Changelog")
    menu(t, "m", "REC 0")
    t.send("A\r")
    t.wait("Health & Performance")
    t.send("5\r")
    t.wait("REC 2")
    menu(t, "m", "Data Tree Explorer")
    t.send("1\r")
    t.wait("Getting started")
    menu(t, "M")
    t.wait("System Changelog")
    t.wait("Health & Performance")
    t.wait("Data Tree Explorer")


def test_the_typed_keys_still_record_and_play(open_terminal):
    t = open_terminal(columns=140)
    t.send("m\r")
    t.wait("REC 0")
    t.send("5\r")
    t.wait("REC 1")
    t.send("m\r")
    eventually(lambda: "REC" not in t.screen()[0], t)
    t.send("1\r")
    t.wait("Getting started")
    t.send("M\r")
    t.wait("Data Tree Explorer")


def test_container_fields_are_recorded_and_played(open_terminal):
    t = open_page(open_terminal, columns=140)
    menu(t, "m", "REC 0")
    t.click("1 Container ID")
    t.send("box5\r")
    wait_value(t, "1 Container ID", "box5")
    t.click("3 Commit hash")
    t.send("beef\r")
    wait_value(t, "3 Commit hash", "beef")
    menu(t, "m")
    eventually(lambda: "REC" not in t.screen()[0], t)
    menu(t, "X", "Saved files are not changed.")
    t.send("y")
    wait_value(t, "1 Container ID", "(empty)")
    menu(t, "1", "Getting started")
    menu(t, "M")
    t.wait("Container Workspace", timeout=15)
    wait_value(t, "3 Commit hash", "beef", timeout=15)
    assert value_under(t, "1 Container ID") == "box5"


def test_live_typing_in_the_plan_is_recorded_and_played(open_terminal, home):
    t = open_terminal(columns=140)
    t.send("0\r")
    t.wait("Shared Planning Editor")
    menu(t, "m", "REC 0")
    t.send("i\r")
    t.wait("EDITING")
    t.send("Zoë 東京")
    quiet(t, 0.5)
    t.send(DOWN + "!")
    quiet(t, 0.3)
    t.send(UP + "\x13")
    quiet(t, 0.5)
    t.send(ESC)
    t.wait("PLAN VIEW")
    menu(t, "m")
    eventually(lambda: "REC" not in t.screen()[0], t)
    before = plan_text(home)
    assert "Zoë" in before and "!" in before
    menu(t, "M")
    # It starts where the cursor was, and not where it was left.
    eventually(lambda: plan_text(home).splitlines()[0].startswith("Zoë 東京Zoë 東京") and plan_text(home).count("!") == 2, t)


def test_a_saved_macro_plays_in_another_size_and_language(open_terminal, home):
    t = open_terminal(rows=50, columns=160)
    menu(t, "m", "REC 0")
    t.pick("7 Changelog")
    t.wait("REC 1")
    t.send("5\r")
    t.wait("REC 2")
    save_as(t, "K", "tour")
    saved = (macros(home) / "tour.macro").read_text()
    assert saved.startswith("# Glia macro 1")
    t.close()

    other = Terminal(home, rows=20, columns=70, LC_ALL="C.UTF-8", GLIA_LANG="de")
    try:
        other.wait("Glia: ")
        other.send(F10)
        quiet(other, 0.4)
        other.send("G")
        quiet(other, 0.8)
        other.send("\r")                      # the first in the list
        quiet(other, 0.8)
        other.send(F10)
        quiet(other, 0.4)
        other.send("M")
        quiet(other, 0.8)
        other.send("y")
        eventually(lambda: any("glia_rules" in row for row in other.screen()), other)
    finally:
        other.close()
        t.master, t.slave = os.openpty()      # for the fixture to close


def test_escape_stops_playback(open_terminal, home):
    store_macro(home, *[("input", "Glia", -1, key) for key in "57574575745757457"])
    t = open_terminal(columns=140)
    load_and_play(t)
    t.send("y")
    t.wait("PLAY")
    t.send(ESC)
    eventually(lambda: "PLAY" not in t.screen()[0], t)


def test_playback_stops_where_the_page_differs(open_terminal, home):
    store_macro(home, ("input", "Container", -1, "1"), ("input", "Glia", -1, "5"))
    t = open_terminal(columns=140)
    load_and_play(t)
    t.send("y")
    eventually(lambda: "PLAY" not in t.screen()[0] and any("Playback stopped" in row for row in t.screen()), t)
    assert not any("Data Tree Explorer" in row for row in t.screen())


def test_a_loaded_macro_shows_its_steps_before_it_plays(open_terminal, home):
    store_macro(home, ("input", "Glia", -1, "about"), ("input", "Glia", -1, "5"))
    t = open_terminal(columns=140)
    load_and_play(t)
    screen = t.screen()
    assert any("1. Dashboard panels: enter about" in row for row in screen)
    assert any("2. Dashboard panels: enter 5" in row for row in screen)
    t.send("\r")                              # Cancel is highlighted
    t.wait("Glia: ")
    quiet(t, 1)
    assert "PLAY" not in t.screen()[0]
    assert not any("Data Tree Explorer" in row for row in t.screen())


def test_a_macro_cant_answer_a_confirmation(open_terminal, home):
    store_macro(home, ("input", "Glia", -1, "workspace-mesh"), ("input", "Glia", -1, "y"))
    t = open_terminal(columns=140)
    load_and_play(t)
    t.send("y")
    t.wait("- Run workspace-mesh -")
    quiet(t, 1.5)
    assert any("- Run workspace-mesh -" in row for row in t.screen())
    assert not (home / "graph.csv").exists()


def test_a_macro_cant_unlock_the_session(open_terminal, home):
    store_macro(home, ("input", "Glia", -1, "L"), ("prompt", "Set session PIN", -1, "1"),
                ("prompt", "Enter PIN to unlock", -1, "1"))
    t = open_terminal(columns=140)
    load_and_play(t)
    t.send("y")
    t.wait("Set session PIN:")
    quiet(t, 1.5)
    assert any("Set session PIN:" in row for row in t.screen())


def test_a_pin_isnt_recorded(open_terminal, home):
    t = open_terminal(columns=140)
    menu(t, "m", "REC 0")
    t.send("L\r")
    t.wait("Set session PIN:")
    t.send("7391\r")
    t.wait("Enter PIN to unlock")
    t.send("7391\r")
    t.wait("REC")
    save_as(t, "K", "lock")
    assert "7391" not in (macros(home) / "lock.macro").read_text()


def test_the_list_of_steps_names_the_fields(open_terminal, home):
    store_macro(home, ("input", "*", -1, "nav:C"), ("input", "Container", -1, "3"), ("field", "3", 1, "beef"))
    t = open_terminal(columns=140)
    load_and_play(t)
    t.wait("Commit hash: fill in beef")


@pytest.mark.parametrize("steps,question,untouched", [
    ([("input", "*", -1, "nav:C"), ("input", "Container", -1, "W")], "presses Save config", "glia_container.yaml"),
    ([("input", "*", -1, "nav:0"), ("input", "Plan", -1, "file:planted.md")], "opens or creates a plan file", "planted.md"),
    ([("input", "*", -1, "nav:0"), ("input", "Plan", -1, "f"), ("prompt", "Plan file path", -1, "planted.md")],
     "opens or creates a plan file", "planted.md"),
    ([("input", "Glia", -1, "E"), ("prompt", "Format (md/csv/json)", -1, "md"),
      ("prompt", "Enter filename (or leave blank for default)", -1, "planted.md")], "writes an export", "planted.md"),
])
@pytest.mark.parametrize("answer", ["n", "y"])
def test_a_loaded_macro_asks_before_it_writes(open_terminal, home, steps, question, untouched, answer):
    store_macro(home, *steps)
    t = open_terminal(columns=140)
    load_and_play(t)
    t.send("y")
    t.wait(question, timeout=15)
    assert not (home / untouched).exists()
    t.send(answer)
    if answer == "y":
        eventually(lambda: (home / untouched).exists(), t)
    else:
        quiet(t, 1.2)
        assert not (home / untouched).exists()
        assert "PLAY" not in t.screen()[0]


def test_a_loaded_macro_asks_before_it_opens_a_file_in_diff(open_terminal, home):
    (home / "secret.txt").write_text("secret-content\n")
    store_macro(home, ("input", "*", -1, "nav:9"), ("input", "Glia", -1, "["), ("input", "Glia", -1, "<"),
                ("field", "<", 1, "secret.txt"))
    t = open_terminal(columns=140)
    load_and_play(t)
    t.send("y")
    t.wait("opens a file in Diff", timeout=15)
    t.send("n")
    quiet(t, 1.2)
    assert not any("secret-content" in row for row in t.screen())


@pytest.mark.parametrize("steps", [
    [("input", "Plan", -1, "set:1:planted")],
    [("input", "Plan", -1, "i"), ("type", "document", -1, "planted")],
])
def test_a_loaded_macro_asks_before_it_edits_a_plan(open_terminal, home, steps):
    store_macro(home, ("input", "*", -1, "nav:0"), *steps)
    t = open_terminal(columns=140)
    load_and_play(t)
    t.send("y")
    t.wait("edits this plan", timeout=15)
    t.send("n")
    quiet(t, 1.2)
    assert "planted" not in plan_text(home)


@pytest.mark.parametrize("step", [
    ("input", "Glia", -1, "nav:W"), ("input", "Glia", -1, "nav:G"), ("input", "Glia", -1, "M"), ("input", "Glia", -1, "m"),
    ("input", "*", -1, "about"), ("input", "Glia", -1, "a\x1b[2J"), ("input", "Glia", -1, "a‮b"),
    ("shell", "Glia", -1, "x"), ("key", "document", 99999, "down"), ("key", "document", 1, "format-disk"),
    ("type", "Glia", -1, "x"), ("click", "document", 0, "nav:Q"), ("input", "Glia", "x", "5"),
])
def test_a_macro_with_a_step_that_cant_be_recorded_isnt_loaded(open_terminal, home, step):
    store_macro(home, ("input", "Glia", -1, "5"), step)
    t = open_terminal(columns=140)
    load(t, "G")
    t.wait("isn't a valid step")
    t.send("\r")
    t.wait("Glia: ")
    t.open_menu("Macro")
    t.wait("M  Play")
    t.send(DOWN * 2)
    t.wait("There is no macro yet")


def test_another_kind_of_file_isnt_replaced_by_a_macro(open_terminal, home):
    (home / "notes.txt").write_text("mine\n")
    t = open_terminal(columns=140)
    menu(t, "m", "REC 0")
    t.send("5\r")
    t.wait("REC 1")
    save_as(t, "K", f"{home}/notes.txt", done=None)
    t.wait("isn't a Glia macro")
    assert (home / "notes.txt").read_text() == "mine\n"


@pytest.mark.parametrize("key", ["m", "G"])
def test_an_unsaved_macro_isnt_lost_unasked(open_terminal, home, key):
    store_macro(home, ("input", "Glia", -1, "7"))
    t = open_terminal(columns=140)
    menu(t, "m", "REC 0")
    t.send("5\r")
    t.wait("REC 1")
    menu(t, "m")
    eventually(lambda: "REC" not in t.screen()[0], t)
    if key == "G":
        load(t, key)
    else:
        menu(t, key)
    t.wait("Replace it?")


def test_a_long_session_of_typing_is_recorded_whole(open_terminal, home):
    t = open_terminal(columns=140)
    t.send("0\r")
    t.wait("Shared Planning Editor")
    menu(t, "m", "REC 0")
    t.send("i\r")
    t.wait("EDITING")
    for _ in range(30):                        # 7500 characters
        t.send("x" * 250)
        quiet(t, 0.15)
    eventually(lambda: plan_text(home).count("x") >= 7500, t, timeout=30)
    t.send(ESC)
    t.wait("PLAN VIEW")
    assert "REC" in t.screen()[0]
    save_as(t, "K", "long")
    assert (macros(home) / "long.macro").read_text().count("x") >= 7500


def test_a_key_mapping_of_m_is_respected(open_terminal, home):
    (home / "config.yaml").write_text("keymap: m=view_workspace\n")
    t = open_terminal()
    t.send("m\r")
    t.wait("Workspace Nodes Status")
    assert "REC" not in t.screen()[0]


def test_saving_again_offers_the_path_it_was_saved_to(open_terminal, home):
    t = open_terminal(columns=140)
    menu(t, "m", "REC 0")
    t.send("5\r")
    t.wait("REC 1")
    save_as(t, "K", f"{home}/tour.macro")
    menu(t, "K", "Enter Save")
    screen = t.wait("tour.macro")
    assert not any("/.glia/macros" in row for row in screen)     # in the folder it was saved to


def test_quitting_tells_of_an_unsaved_macro(open_terminal):
    t = open_terminal(columns=140)
    menu(t, "m", "REC 0")
    t.send("5\r")
    t.wait("REC 1")
    menu(t, "Q", "Leave glia")
    t.wait("The macro hasn't been saved")
