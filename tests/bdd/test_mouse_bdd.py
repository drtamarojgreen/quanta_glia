"""BDD scenarios for the dashboard in a terminal: the mouse, the top bar and the help line.

glia runs in a pseudo-terminal. Every redraw starts at the top left and ends its rows with a
line break, so the last redraw can be read as a list of rows and clicked by its text.
"""
import codecs
import fcntl
import os
import pty
import re
import select
import signal
import struct
import subprocess
import termios
import time

from bdd_support import GLIA, env_for, git, home, make_clone, needs_glia
from test_container_workspace_bdd import DOCKER
import pytest

pytestmark = needs_glia

LEFT, RIGHT, UP, DOWN, SHIFT_TAB = "\x1b[D", "\x1b[C", "\x1b[A", "\x1b[B", "\x1b[Z"
START = "\x1b[?25l\x1b[H"
END = re.compile(r"\x1b\[0m\x1b\[(\d+);(\d+)H")    # and where the cursor is left


class Terminal:
    def __init__(self, home, rows=40, columns=100, **extra):
        self.master, self.slave = pty.openpty()
        self.resize(rows, columns)
        env = {**env_for(home), "TERM": "xterm-256color", "LC_ALL": "C", "GLIA_LANG": "", **extra}
        self.before = termios.tcgetattr(self.slave)
        self.process = subprocess.Popen([GLIA, "status"], stdin=self.slave, stdout=self.slave, stderr=self.slave,
                                        cwd=str(home), env=env, start_new_session=True)
        self.output = ""
        self.decoder = codecs.getincrementaldecoder("utf-8")("replace")  # a read can end inside a character

    def resize(self, rows, columns):
        self.rows, self.columns = rows, columns
        fcntl.ioctl(self.slave, termios.TIOCSWINSZ, struct.pack("HHHH", rows, columns, 0, 0))

    def pump(self, seconds):
        if select.select([self.master], [], [], seconds)[0]:
            self.output += self.decoder.decode(os.read(self.master, 65536))

    def last(self):
        """The last complete redraw, and the row and column of the cursor after it."""
        ends = list(END.finditer(self.output))
        if not ends:
            return "", (0, 0)
        start = self.output.rfind(START, 0, ends[-1].start())
        return self.output[start + len(START):ends[-1].start()], (int(ends[-1][1]) - 1, int(ends[-1][2]) - 1)

    def cursor(self):
        return self.last()[1]

    def screen(self):
        frame = self.last()[0]
        return [re.sub(r"\x1b\[[0-9;?]*[A-Za-z]", "", row) for row in frame.split("\r\n")]

    def wait(self, text, timeout=8):
        """Waits until the current screen has the text, and glia is reading the mouse."""
        end = time.time() + timeout
        while time.time() < end:
            listening = self.output.rfind("\x1b[?1000h") > self.output.rfind("\x1b[?1000l")
            if listening and any(text in row for row in self.screen()):
                return self.screen()
            self.pump(0.05)
        raise AssertionError(f"{text!r} is not on the screen:\n" + "\n".join(self.screen()))

    def send(self, keys):
        os.write(self.master, keys.encode())

    def mouse(self, button, row, column):
        self.send(f"\x1b[<{button};{column + 1};{row + 1}M")
        if button < 64:
            self.send(f"\x1b[<{button};{column + 1};{row + 1}m")

    def click(self, text):
        for row, line in enumerate(self.wait(text)):
            if text in line:
                return self.mouse(0, row, line.index(text) + 1)

    MENUS = {"File": "BOWFUXQ", "Work": "10JZ2C9$@", "Monitor": "A!348*", "Reference": "567HP", "Session": "SITLQ",
             "Macro": "GmMK"}

    def open_menu(self, title):
        """Clicks a title in the menu bar, which is the only row where it is looked for."""
        self.wait(title)
        self.mouse(0, 0, self.screen()[0].index(f" {title} ") + 1)

    def pick(self, item):
        """Selects an item of a menu, given as its key and its label."""
        key, label = item.split(" ", 1)
        self.open_menu(next(title for title, keys in self.MENUS.items() if key in keys))
        self.click(f"{key}  {label}")

    def help(self):
        return " ".join(row.strip() for row in self.screen()[-2:])

    def close(self):
        if self.process.poll() is None:
            self.process.kill()
        self.process.wait()
        os.close(self.master)
        os.close(self.slave)


@pytest.fixture
def open_terminal(home):
    opened = []

    def start(**options):
        opened.append(Terminal(home, **options))
        opened[-1].wait(" Monitor ")
        return opened[-1]
    yield start
    for terminal in opened:
        terminal.close()


@pytest.mark.parametrize("label,heading", [
    ("3 Notifications", "Notifications History"), ("9 Diff", "Side-by-Side Diff Viewer"),
    ("S Settings", "System Settings"), ("* Benchmarks", "System Benchmarks"),
    ("C Container", "Container Workspace"), ("H Help", "Keyboard Cheat Sheet"), ("P Palette", "Palette Search"),
])
def test_clicking_in_the_menus_opens_the_feature(open_terminal, label, heading):
    t = open_terminal()
    t.pick(label)
    t.wait(heading)


@pytest.mark.parametrize("rows,columns", [(24, 80), (40, 100), (60, 250), (15, 60)])
def test_the_bar_is_on_top_and_the_help_at_the_bottom(open_terminal, rows, columns):
    t = open_terminal(rows=rows, columns=columns)
    screen = t.screen()
    assert len(screen) == rows
    assert all(len(line) <= columns for line in screen)
    assert "File" in screen[0]
    help_at = next(i for i, line in enumerate(screen) if line.startswith(" Help: "))
    assert help_at >= rows - 2
    assert "then Enter." in t.help()          # wrapped rather than cut off
    assert "Glia:" in screen[help_at - 1]


def test_arrow_keys_pick_a_feature_and_show_its_help(open_terminal):
    t = open_terminal()
    t.send(RIGHT)                            # opens the menu at the open feature
    t.wait("Help: System status, and every command")
    t.send(DOWN * 4)                         # past Plan, Taskbox and Workflows
    t.wait("Help: Branch and changes of each repository")
    t.send(RIGHT + DOWN * 2)                 # in the next menu
    t.wait("Help: What happened in this session")
    t.send("\r")
    t.wait("Notifications History")
    t.send(LEFT)
    t.wait("Help: What happened in this session")      # starts from the open feature


def test_the_bar_leaves_the_container_page_and_other_pages(open_terminal):
    t = open_terminal()
    t.pick("C Container")
    t.wait("Container Workspace")
    t.pick("1 Dashboard")                 # on the page itself, 1 is the container ID
    t.wait("- Commands -")
    t.pick("H Help")
    t.pick("9 Diff")
    t.wait("Side-by-Side Diff Viewer")
    t.pick("P Palette")
    t.pick("S Settings")
    t.wait("System Settings")
    t.send("V\r")
    t.wait("(Vim)")
    t.pick("9 Diff")
    t.wait("Glia:")
    t.wait("Side-by-Side Diff Viewer")


def test_every_field_and_button_has_help_at_the_bottom(open_terminal):
    t = open_terminal()
    t.pick("C Container")
    t.wait("Container Workspace")
    for text in ("ID or name of a running container", "What git clone gets", "The commit to start from",
                 "Clone, check out the commit", "Copy the repository as it is now", "Remove the repository and archives",
                 "File or directory to copy", "Pick a file in the file browser", "Write what changed since the commit", "Copy REPO.patch to the host",
                 "Copy the path above"):
        t.send("\t")
        t.wait("Help: " + text)
        assert text in t.help()
    t.send(SHIFT_TAB)
    t.wait("Help: Copy REPO.patch to the host")


def test_clicking_a_field_edits_it_and_escape_keeps_it(open_terminal):
    t = open_terminal()
    t.pick("C Container")
    t.click("(empty)")                      # the value row belongs to the field too
    t.wait("Help: ID or name of a running container")
    t.send("boy\x7fx1\r")
    t.wait(" box1 ")
    t.click("1 Container ID")
    t.wait("Esc cancels")
    t.send("other")
    t.wait(" box1other")
    t.send("\x1b")
    t.wait(" box1 ")


def test_setup_and_clean_with_the_mouse(home, tmp_path, open_terminal):
    clone, remote = make_clone(tmp_path / "origin", "proj")
    docker = tmp_path / "bin" / "docker"
    docker.parent.mkdir()
    docker.write_text(DOCKER)
    docker.chmod(0o755)
    inside = tmp_path / "inside"
    inside.mkdir()
    t = open_terminal(rows=50, FAKE_HOME=str(inside), FAKE_LOG=str(tmp_path / "log"),
                      PATH=f"{docker.parent}{os.pathsep}{os.environ['PATH']}")
    t.pick("C Container")
    for field, value in (("1 Container ID", "box1"), ("2 Repository URL", str(remote)), ("3 Commit hash", git(clone, "rev-parse", "HEAD"))):
        t.click(field)
        t.wait("Esc cancels")
        t.send(value + "\r")
        t.wait("Container: ")
    t.click("S Setup")
    t.wait("Ready to edit")
    assert (home / "proj_start.tar").exists()

    t.click("C Clean")
    t.click("n No")
    t.wait("nothing was removed")
    assert (inside / "proj").exists()
    t.click("C Clean")
    t.wait("y Yes")
    t.send("\r")                            # No is highlighted, so a stray Enter is safe
    t.wait("nothing was removed")
    t.click("C Clean")
    t.click("y Yes")
    t.wait("Clean finished")
    assert list(inside.iterdir()) == []


def test_clicking_a_command_asks_then_runs_it(home, open_terminal):
    t = open_terminal(rows=70)

    def wait_for_output(text):
        end = time.time() + 8
        while not (text in t.output[start:] and "click anywhere" in t.output[start:]) and time.time() < end:
            t.pump(0.05)
        assert text in t.output[start:]
    for button, output in (("n Cancel", None), ("d Dry run", "would be executed"), ("y Run", "graph.csv")):
        t.click("workspace-mesh     Integrate")          # in the list, not in a notification
        t.wait("- Run workspace-mesh -")
        start = len(t.output)
        assert not (home / "graph.csv").exists()
        t.click(button)
        if output and button != "y Run":
            wait_for_output(output)
        elif output:
            wait_for_output("click anywhere")
            assert (home / "graph.csv").exists()
        if output:
            t.mouse(0, 5, 5)
        t.wait("Glia: ")
    t.wait("Direct Execution:")


def test_palette_entries_can_be_clicked(open_terminal):
    t = open_terminal()
    t.pick("P Palette")
    t.wait("Palette Search")
    assert "Letters of a command's name" in t.help()
    t.send("/^about$/\r")
    t.click("[1] about")
    t.wait("- Run about -")


def test_the_wheel_and_keys_scroll_but_the_bar_stays(open_terminal):
    t = open_terminal(rows=18, columns=80)
    t.wait("Lines 1-")
    t.mouse(65, 10, 10)
    t.wait("Lines 4-")
    t.send(DOWN)
    screen = t.wait("Lines 5-")
    assert "Monitor" in screen[0]
    t.mouse(64, 10, 10)
    t.wait("Lines 2-")
    t.send(UP * 5)
    t.wait("Lines 1-")
    t.pick("9 Diff")                      # the bar is still where it is drawn
    t.wait("Side-by-Side Diff Viewer")


def test_tab_scrolls_to_what_it_highlights(open_terminal):
    t = open_terminal(rows=24, columns=80)
    t.send(SHIFT_TAB)                       # the last command
    screen = t.wait("Help: Synchronize multi-repository")
    assert any("workspace-sync" in row for row in screen)


def test_typing_still_works(open_terminal):
    t = open_terminal()
    t.send("9\r")
    t.wait("Side-by-Side Diff Viewer")
    t.send("acmé\x7fe\x7f")                # é is one character to erase
    t.wait("Glia: acm ")
    t.send("\x154\r")
    t.wait("Session Audit Trail")


def test_resizing_redraws(open_terminal):
    t = open_terminal(rows=40, columns=100)
    t.resize(30, 70)
    end = time.time() + 5
    while len(t.screen()) != 30 and time.time() < end:
        t.pump(0.05)
    assert len(t.screen()) == 30 and all(len(row) <= 70 for row in t.screen())


def test_a_locked_session_has_no_top_bar(open_terminal):
    t = open_terminal()
    t.send("L\r")
    t.wait("Set session PIN")                # the first lock asks for the PIN, which is kept in memory only
    t.send("1234\r")
    screen = t.wait("Enter PIN to unlock")
    assert not any(" Monitor " in row for row in screen)
    t.send("0\r")
    t.wait("Invalid PIN")
    t.send("1234\r")
    t.wait(" Monitor ")


@pytest.mark.parametrize("leave", ["click", "q\r", "\x04", "\x03", signal.SIGTERM])
def test_leaving_restores_the_terminal(open_terminal, leave):
    t = open_terminal()
    if leave == "click":
        t.pick("Q Quit")
        t.click("y Quit")
    elif isinstance(leave, str):
        t.send(leave)
        if leave.startswith("q"):
            t.wait("Leave glia")
            t.send("y")
    else:
        t.process.send_signal(leave)
    code = t.process.wait(timeout=8)
    while select.select([t.master], [], [], 0.1)[0]:
        t.pump(0)
    assert code == {"\x03": -signal.SIGINT, signal.SIGTERM: -signal.SIGTERM}.get(leave, 0)
    assert termios.tcgetattr(t.slave) == t.before
    assert t.output.rfind("\x1b[?1000l") > t.output.rfind("\x1b[?1000h")
