"""BDD scenarios for editing the container workspace's fields in a terminal, and its saved configuration."""
import os
import re
import signal
import stat
import time

from bdd_support import glia, home, needs_glia
from test_container_workspace_bdd import box
from test_mouse_bdd import LEFT, RIGHT, SHIFT_TAB, open_terminal
import pytest

pytestmark = needs_glia

CONFIG = "glia_container.yaml"
SAVED = {"container_id": "box1", "repository_url": "https://example.com/org/proj.git", "commit_hash": "abc1234",
         "copy_path": "proj/out"}


def write_config(home, **values):
    (home / CONFIG).write_text("".join(f'{k}: "{v}"\n' for k, v in {**SAVED, **values}.items()))


def read_config(home):
    lines = [line for line in (home / CONFIG).read_text().splitlines() if not line.startswith("#")]
    return {k: v.strip('"') for k, v in (line.split(": ", 1) for line in lines)}


def open_page(open_terminal, **options):
    t = open_terminal(**options)
    t.pick("C Container")
    t.wait("- Container Workspace -")
    return t


def row_of(t, text):
    return next(i for i, row in enumerate(t.screen()) if text in row)


def left_panel(t, row):
    """The text of a row in the left panel, between its shaded sides."""
    side = re.search(r"^  :(.*?):(?=\s|$)", t.screen()[row])
    return side[1].strip()


def value_under(t, label):
    """The text in the left panel below a field's label. A value too long for a row goes on to
    the next, and then fills its row to the panel's edge, which depends on how long paths are."""
    screen = t.screen()
    row = row_of(t, label) + 1
    value = ""
    while row < len(screen):
        side = re.search(r"^  :(.*?):(?=\s|$)", screen[row])
        if not side:
            break
        value += side[1].strip()
        full = len(side[1]) - len(side[1].rstrip()) <= 2 and len(side[1].strip()) > 0
        if not full:
            break
        row += 1
    return value


def wait_value(t, label, value, timeout=8):
    end = time.time() + timeout
    while value_under(t, label) != value and time.time() < end:
        t.pump(0.05)
    assert value_under(t, label) == value


# ---------------------------------------------------------- typing in place ---
def test_text_appears_in_the_field_at_the_cursor(open_terminal):
    t = open_page(open_terminal)
    t.click("2 Repository URL")
    t.wait("Help: What git clone gets")
    row = row_of(t, "2 Repository URL") + 1
    start = t.cursor()
    assert start == (row, 5)                 # in the field, not at the prompt
    t.send("abc")
    wait_value(t, "2 Repository URL", "abc")
    assert t.cursor() == (row, 8)
    assert not any("abc" in line for line in t.screen()[row + 1:])


def test_editing_keys_work_at_the_cursor(open_terminal):
    t = open_page(open_terminal)
    t.click("1 Container ID")
    t.send("bx" + LEFT + "o")
    wait_value(t, "1 Container ID", "box")
    t.send("\x1b[H" + "my-" + "\x1b[F" + "12" + "\x7f")
    wait_value(t, "1 Container ID", "my-box1")
    t.send("\x1b[H" + "\x1b[3~" * 3 + RIGHT)
    wait_value(t, "1 Container ID", "box1")
    assert t.cursor() == (row_of(t, "1 Container ID") + 1, 6)
    t.send("\x15" + "é" * 3 + LEFT + "\x7f")
    wait_value(t, "1 Container ID", "éé")
    t.send("\r")
    t.wait("Help: What git clone gets")      # Enter moves on to the next field


def test_long_text_wraps_inside_the_field_with_the_cursor(open_terminal):
    t = open_page(open_terminal, columns=80)
    t.click("2 Repository URL")
    text = "https://example.com/a/long/organization/name/repository.git"
    t.send(text)
    t.wait("ository.git")
    row = row_of(t, "2 Repository URL") + 1
    width = 32
    assert left_panel(t, row) == text[:width]
    assert left_panel(t, row + 1) == text[width:]
    assert t.cursor() == (row + 1, 5 + len(text) - width)


def test_typing_on_a_highlighted_field_goes_into_it(open_terminal):
    t = open_page(open_terminal)
    t.send("\t")
    t.wait("Help: ID or name")
    t.send("quick")                           # q alone would go back, were it a command
    wait_value(t, "1 Container ID", "quick")


def test_the_whole_form_can_be_filled_without_the_mouse(open_terminal, home):
    t = open_page(open_terminal)
    t.send("\tbox1\rhttps://example.com/r.git\rabc1234\r")   # as fast as a paste
    t.wait("Help: Clone, check out the commit")
    assert (value_under(t, "1 Container ID"), value_under(t, "2 Repository URL"), value_under(t, "3 Commit hash")) == (
        "box1", "https://example.com/r.git", "abc1234")
    t.send("W\r")
    t.wait("Saved glia_container.yaml")
    assert read_config(home)["commit_hash"] == "abc1234"


def test_clicking_elsewhere_keeps_the_text_and_goes_there(open_terminal):
    t = open_page(open_terminal)
    t.click("1 Container ID")
    t.send("box1")
    wait_value(t, "1 Container ID", "box1")
    t.click("3 Commit hash")
    t.wait("Help: The commit to start from")
    t.send("abcd")
    wait_value(t, "3 Commit hash", "abcd")
    t.pick("1 Dashboard")
    t.wait("- Commands -")
    t.pick("C Container")
    t.wait("- Container Workspace -")
    assert (value_under(t, "1 Container ID"), value_under(t, "3 Commit hash")) == ("box1", "abcd")


def test_the_field_being_edited_scrolls_into_view(open_terminal):
    t = open_page(open_terminal, rows=16, columns=80)
    t.send("4\r")
    t.wait("Help: File or directory")
    t.send("some/path")
    t.wait("some/path")
    assert left_panel(t, t.cursor()[0]) == "some/path"


# -------------------------------------------------------------------- width ---
@pytest.mark.parametrize("columns", [80, 120, 200])
def test_the_panels_fill_the_terminal(open_terminal, columns):
    t = open_page(open_terminal, columns=columns)
    assert len(t.screen()[row_of(t, "- Container Workspace -")].rstrip()) == columns - 2


def test_both_panels_follow_a_resize_even_while_editing(open_terminal):
    t = open_page(open_terminal, columns=80)

    def widths(columns):
        t.resize(40, columns)
        os.kill(t.process.pid, signal.SIGWINCH)   # the kernel only tells the foreground group
        for _ in range(100):
            row = t.screen()[row_of(t, "- Progress -")]
            if len(row) == columns:
                return [len(part) for part in re.findall(r"\+-[^+]*\+", row)]
            t.pump(0.05)
        raise AssertionError(f"still {len(row)} columns wide")

    narrow, wide = widths(81), widths(160)
    assert wide[0] > narrow[0] and wide[1] > narrow[1]
    t.click("1 Container ID")
    t.send("half")
    wait_value(t, "1 Container ID", "half")
    assert widths(120)[0] > narrow[0]
    t.send("way")
    wait_value(t, "1 Container ID", "halfway")
    assert widths(81) == narrow


# ------------------------------------------------------- saving and loading ---
def test_save_and_load(open_terminal, home):
    t = open_page(open_terminal)
    t.wait("Config: none")
    t.click("1 Container ID")
    t.send('we"ird\\name #1')
    t.click("W Save config")
    t.wait("Config: saved")
    assert stat.S_IMODE((home / CONFIG).stat().st_mode) == 0o600
    again = open_page(open_terminal)
    again.wait("Loaded glia_container.yaml")
    assert value_under(again, "1 Container ID") == 'we"ird\\name #1'
    again.click("1 Container ID")
    again.send("x\r")
    again.wait("Config: not saved")


def test_a_configuration_is_loaded_on_start(home):
    write_config(home)
    out = glia(home, "status", stdin="C\nq\nq\n").stdout
    assert out.index("Loaded glia_container.yaml for the Container page") < out.index("- Container Workspace -")
    for value in SAVED.values():
        assert value in out


def test_a_hand_written_configuration_is_loaded(home):
    (home / CONFIG).write_text("---\n# mine\n\ncontainer_id: box1  # dev\nrepository_url:   'https://example.com/o/r.git'\n"
                               "commit_hash: abc1234\nunknown: x\ncopy_path:\n")
    out = glia(home, "status", stdin="C\nq\nq\n").stdout
    assert " box1 " in out and "# dev" not in out
    assert " https://example.com/o/r.git " in out and " (empty)" in out


@pytest.mark.parametrize("text", ["not a setting\n", 'container_id: "open\n', "container_id: a\x1b[31m\n"])
def test_a_bad_configuration_is_reported_and_not_replaced_unasked(home, text):
    (home / CONFIG).write_text(text)
    out = glia(home, "status", stdin="+\n" * 20 + "C\n1\nbox1\nW\nn\nq\nq\n").stdout
    assert "Unable to load glia_container.yaml" in out and "line 1 isn't a setting" in out
    assert (home / CONFIG).read_text() == text
    glia(home, "status", stdin="C\n1\nbox1\nW\ny\nq\nq\n")
    assert read_config(home)["container_id"] == "box1"


def test_a_failed_save_is_reported(home):
    (home / (CONFIG + ".tmp")).mkdir()
    out = glia(home, "status", stdin="C\n1\nbox1\nW\nq\nq\n").stdout
    assert "[FAIL] Unable to write" in out and "Config: not saved" in out
    assert not (home / CONFIG).exists()


# ------------------------------------------------------ clearing and revert ---
def test_clicking_a_loaded_field_clears_it_and_escape_puts_it_back(open_terminal, home):
    write_config(home)
    t = open_page(open_terminal)
    t.click("box1")
    t.wait("Esc puts back box1")
    assert value_under(t, "1 Container ID") == ""
    assert t.cursor() == (row_of(t, "1 Container ID") + 1, 5)
    t.send("oth")
    wait_value(t, "1 Container ID", "oth")
    t.send("\x1b")
    wait_value(t, "1 Container ID", "box1")
    t.wait("Config: saved")


def test_a_click_or_key_right_after_escape_is_not_lost(open_terminal):
    t = open_page(open_terminal)
    row = row_of(t, "3 Commit hash")
    t.send("\tab\x1b" + f"\x1b[<0;5;{row + 1}M\x1b[<0;5;{row + 1}m" + "abcd")
    wait_value(t, "3 Commit hash", "abcd")
    assert value_under(t, "1 Container ID") == "(empty)"


def test_a_cleared_field_can_be_reverted_later(open_terminal, home):
    write_config(home)
    t = open_page(open_terminal)
    assert not any(" Revert " in row for row in t.screen())
    t.click("abc1234")
    t.wait(" Revert ")
    t.send("def5678\r")
    t.wait("Config: not saved")
    t.click("box1")                          # cleared, then left empty
    t.click("4 Path")
    t.wait("Help: File or directory")
    wait_value(t, "1 Container ID", "(empty)")
    t.send("\x1b")
    t.wait("Help: ")
    for label, value in (("1 Container ID", "box1"), ("3 Commit hash", "abc1234")):
        row = row_of(t, label)
        t.mouse(0, row, t.screen()[row].index(" Revert ") + 1)
        wait_value(t, label, value)
    t.wait("Config: saved")
    assert not any(" Revert " in row for row in t.screen())


def test_revert_works_while_the_field_is_being_edited(open_terminal, home):
    write_config(home)
    t = open_page(open_terminal)
    t.click("box1")
    t.wait("Esc puts back")
    t.send("zzz")
    t.click(" Revert ")
    wait_value(t, "1 Container ID", "box1")


def test_stepping_through_a_loaded_form_changes_nothing(open_terminal, home):
    write_config(home)
    t = open_page(open_terminal)
    t.send("\t" + "\r" * 6)                  # edit and accept each of the three fields
    t.wait("Help: Clone, check out")
    t.wait("Config: saved")
    t.send(SHIFT_TAB + "\r" + "\t")
    t.wait("Config: saved")


def test_clicking_a_changed_field_edits_it_rather_than_clearing_it(open_terminal, home):
    write_config(home)
    t = open_page(open_terminal)
    t.click("box1")
    t.wait("Esc puts back")
    t.send("box2\r")
    wait_value(t, "1 Container ID", "box2")
    t.click("1 Container ID")
    t.wait("Esc cancels")
    t.send("2")
    wait_value(t, "1 Container ID", "box22")


def test_revert_without_a_terminal(home):
    write_config(home)
    out = glia(home, "status", stdin="C\n1\nother\nR1\nq\nq\n").stdout
    assert " other " in out
    assert " box1 " in out[out.rindex("- Container Workspace -"):]


# -------------------------------------------------------------- all together ---
def test_a_session_from_setup_to_clean(box, home, open_terminal, tmp_path):
    """Set up with one start of glia, then pick the work up again from the saved configuration."""
    environment = dict(FAKE_HOME=str(box.path), FAKE_LOG=str(box.log),
                       PATH=f"{tmp_path / 'bin'}{os.pathsep}{os.environ['PATH']}")
    t = open_page(open_terminal, rows=50, columns=140, **environment)
    t.send(f"\tbox1\r{box.url}\r{box.sha}\r")
    t.wait("Help: Clone, check out")
    t.send("\r")
    t.wait("Ready to edit")
    t.click("W Save config")
    t.wait("Saved glia_container.yaml")
    t.pick("Q Quit")
    t.click("y Quit")
    assert t.process.wait(timeout=8) == 0

    (box.path / "proj" / "notes.txt").write_text("edited in the container")
    t = open_page(open_terminal, rows=50, columns=140, **environment)
    t.wait("Loaded glia_container.yaml")
    t.click("A Archive")
    t.wait("Archive finished")
    t.click("4 Path")
    t.send("proj/notes.txt")
    t.click("P Copy")
    t.wait("Copied 1 file")
    assert (home / "notes.txt").read_text() == "edited in the container"
    t.click("C Clean")
    t.click("y Yes")
    t.wait("Clean finished")
    assert list(box.path.iterdir()) == []
    assert (home / "proj_start.tar").exists() and (home / "proj_end.tar").exists()
