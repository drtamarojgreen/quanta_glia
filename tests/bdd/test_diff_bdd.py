"""BDD scenarios for the Diff page, which shows and compares files in the container."""
import os
import re
import signal
import time

from bdd_support import glia, home, needs_glia
from test_container_workspace_bdd import box
from test_mouse_bdd import DOWN, open_terminal
import pytest

pytestmark = needs_glia

OLD = "one\ntwo\nthree\nfour\nfive\n"
NEW = "one\n2\nthree\nfive\nsix\n"


@pytest.fixture
def files(box, home, tmp_path):
    """Two versions of a file in the container, and what a terminal needs to reach it."""
    (box.path / "old.txt").write_text(OLD)
    (box.path / "dir").mkdir()
    (box.path / "dir" / "new.txt").write_text(NEW)
    (home / "glia_container.yaml").write_text('container_id: "box1"\n')
    (tmp_path / "tmp").mkdir()

    class Files:
        path = box.path
        temporary = tmp_path / "tmp"
        environment = dict(FAKE_HOME=str(box.path), FAKE_LOG=str(box.log), TMPDIR=str(tmp_path / "tmp"),
                           PATH=f"{tmp_path / 'bin'}{os.pathsep}{os.environ['PATH']}")

        @staticmethod
        def plain(*keys):
            out = box.run("9", *keys)
            return re.sub(r"\x1b\[[\d;]*m", "", out[out.rindex("Side-by-Side Diff Viewer"):])
    return Files


def rows(text):
    """The rows of the comparison, without what pads them."""
    return [re.sub(r"\s+", " ", line).strip() for line in text.split("\n") if re.match(r"\s*\d+  ?[-+ ]|\s+\d+  \+", line)]


def test_two_files_are_compared_side_by_side(files):
    out = files.plain("<", "old.txt", ">", "dir/new.txt")
    assert "1 line changed, 1 added, 1 removed" in out
    assert rows(out) == ["1 one 1 one", "2 - two 2 + 2", "3 three 3 three", "4 - four", "5 five 4 five", "5 + six"]
    assert list(files.temporary.iterdir()) == []


@pytest.mark.parametrize("key", ["<", ">"])
def test_one_file_is_shown_on_its_own(files, key):
    out = files.plain(key, "old.txt")
    assert "5 lines" in out
    for number, word in enumerate(OLD.split(), 1):
        assert re.search(rf"^ *{number}  {word} *$", out, re.M)


def test_files_that_are_the_same(files):
    assert "The files are the same." in files.plain("<", "old.txt", ">", "~/old.txt")


def test_absolute_paths_and_blank_leaves_a_side_out(files):
    out = files.plain("<", str(files.path / "old.txt"), ">", "dir/new.txt", "<", "")
    assert "5 lines" in out and "- two" not in out and "six" in out


def test_files_are_read_again_on_request(files, open_terminal):
    t = open_terminal(**files.environment)
    t.pick("9 Diff")
    t.click("< Original")
    t.send("old.txt\r")
    t.wait("5 lines")
    (files.path / "old.txt").write_text(OLD + "later\n")
    t.click("R Reload")
    t.wait("6 lines")


@pytest.mark.parametrize("path,message", [
    ("nope.txt", "No such file"), ("dir", "This is a directory"), ("binary", "This is a binary file"),
    ("large", "The file is larger than 1 MB"),
])
def test_what_cannot_be_shown_is_explained(files, path, message):
    (files.path / "binary").write_bytes(b"a\0b")
    (files.path / "large").write_text("x" * 1_000_001)
    assert message in files.plain("<", path, ">", "old.txt")


def test_the_container_has_to_be_set_and_exist(files, home):
    (home / "glia_container.yaml").write_text('container_id: "gone"\n')
    assert "No such container: gone" in files.plain("<", "old.txt").replace("\n", " ")
    (home / "glia_container.yaml").unlink()
    out = files.plain("<", "old.txt")
    assert "Enter a valid container ID" in out and "No container" in out


def test_paths_are_not_run_by_a_shell(files, home):
    name = "$(touch pwned)`touch pwned`'; touch pwned; \" -n"
    (files.path / name).write_text("odd name\n")
    (files.path / "-rf").write_text("dash\n")
    assert "odd name" in files.plain("<", name)
    assert "dash" in files.plain("<", "-rf")
    assert not list(home.rglob("pwned")) and not list(files.path.rglob("pwned"))


def test_file_contents_cannot_control_the_terminal_or_the_page(files, box):
    (files.path / "evil").write_text("\x1b]0;title\x07\x1b[2Jred\n\x01q\x1fhelp\x02link\x03\n--- heading ---\n@@ -1 +1 @@\n\tindented\n")
    out = box.run("9", "<", "evil", ">", "old.txt")
    page = out[out.rindex("Side-by-Side Diff Viewer"):]
    assert "\x1b]0" not in page and "\x1b[2J" not in page and "\x01" not in page
    assert "[2Jred" in page and "    indented" in page and "--- heading ---" in page


def test_only_changes_hides_the_rest(files):
    numbers = [f"line {i}" for i in range(1, 101)]
    (files.path / "a").write_text("\n".join(numbers) + "\n")
    numbers[49] = "changed"
    (files.path / "b").write_text("\n".join(numbers) + "\n")
    whole = files.plain("<", "a", ">", "b")
    assert "line 10 " in whole and "unchanged" not in whole
    short = files.plain("<", "a", ">", "b", "f")
    assert "... 46 unchanged" in short and "... 47 unchanged" in short
    assert "line 47 " in short and "line 53 " in short and "line 46 " not in short and "line 54 " not in short


# --------------------------------------------------------------- in a terminal ---
def open_both(open_terminal, files, **options):
    t = open_terminal(**options, **files.environment)
    t.pick("9 Diff")
    t.click("< Original")
    t.wait("File in the container for the left side")
    t.send("old.txt\r")
    t.wait("File in the container for the right side")   # Enter moves on to it
    t.send("dir/new.txt\r")                                # and typing goes into it
    t.wait("1 line changed")
    return t


def test_paths_are_typed_into_their_fields(open_terminal, files):
    t = open_terminal(columns=100, **files.environment)
    t.pick("9 Diff")
    t.click("> Modified")
    t.wait("File in the container for the right side")
    row = next(i for i, line in enumerate(t.screen()) if "> Modified" in line)
    start = t.screen()[row].index("> Modified")
    t.send("dir/n")
    t.wait(" dir/n ")
    assert t.cursor() == (row + 1, start + 1 + len("dir/n"))
    t.send("\x1b")
    t.wait("Glia: ")
    assert not any("dir/n" in line for line in t.screen())


def test_the_comparison_has_line_numbers_and_no_pipes(open_terminal, files):
    t = open_both(open_terminal, files, columns=100, LC_ALL="C.UTF-8")
    screen = t.screen()
    first = next(i for i, line in enumerate(screen) if "one" in line)
    assert re.fullmatch(r" +1    one +1    one *▒?\s*", screen[first])      # up to the panel's edge
    assert re.fullmatch(r" +2  - two +2  \+ 2 *▒?\s*", screen[first + 1])
    assert not any(mark in line for line in screen[first:first + 6] for mark in "|│┼")


def test_the_comparison_follows_the_width(open_terminal, files):
    t = open_both(open_terminal, files, columns=80)

    def right():
        row = next(row for row in t.screen() if "- two" in row)
        return row.index(" 2  + 2") + 1
    for columns in (180, 60, 121):
        t.resize(40, columns)
        os.kill(t.process.pid, signal.SIGWINCH)
        expected = 2 + (columns - 4 - 2) // 2 + 2 + 1
        end = time.time() + 5
        while right() != expected and time.time() < end:
            t.pump(0.05)
        assert right() == expected


def test_the_bar_works_while_a_path_is_being_typed(open_terminal, files):
    t = open_terminal(**files.environment)
    t.pick("9 Diff")
    t.click("< Original")
    t.send("old.txt")
    t.wait(" old.txt ")
    t.pick("S Settings")
    t.wait("System Settings")
    t.pick("9 Diff")
    t.wait("5 lines")


def test_a_long_file_scrolls_without_delay(open_terminal, files):
    (files.path / "long").write_text("".join(f"this is line number {i}\n" for i in range(1, 30001)))
    t = open_terminal(rows=30, **files.environment)
    t.pick("9 Diff")
    t.click("< Original")
    t.send("long\r")
    t.wait("30000 lines", timeout=20)
    start = time.time()
    for i in range(40):
        t.send(DOWN)
        t.wait(f"Lines {i + 2}-")
    assert time.time() - start < 6


def test_host_files_can_be_viewed_and_compared_without_a_container(home):
    (home / "a.txt").write_text(OLD)
    (home / "b.txt").write_text(NEW)
    out = glia(home, "status", stdin="9\n[\n]\n<\na.txt\n>\nb.txt\nq\n").stdout
    page = re.sub(r"\x1b\[[\d;]*m", "", out[out.rindex("Side-by-Side Diff Viewer"):])
    assert "Left: Host" in page and "Right: Host" in page
    assert "1 line changed, 1 added, 1 removed" in page
    assert rows(page) == ["1 one 1 one", "2 - two 2 + 2", "3 three 3 three", "4 - four", "5 five 4 five", "5 + six"]


def test_host_and_container_files_can_be_compared_together(files, home):
    (home / "host_new.txt").write_text(NEW)
    out = files.plain("<", "old.txt", "]", ">", "host_new.txt")
    assert "Left: Container" in out and "Right: Host" in out
    assert "1 line changed, 1 added, 1 removed" in out

    prefixed = files.plain("<", "old.txt", ">", "host:host_new.txt")
    assert "1 line changed, 1 added, 1 removed" in prefixed


def test_host_toggle_works_in_a_terminal(open_terminal, home):
    (home / "local.txt").write_text(OLD)
    t = open_terminal(columns=120)
    t.pick("9 Diff")
    t.click("[ Left: Container")
    t.wait("[ Left: Host")
    t.click("< Original")
    t.wait("File on the host for the left side")
    t.send("local.txt\r")
    t.wait("5 lines")
