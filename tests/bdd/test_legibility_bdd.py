"""BDD scenarios for how the container page is laid out and styled."""
import re

from bdd_support import glia, home, needs_glia
from test_container_editing_bdd import left_panel, open_page, row_of, write_config
from test_mouse_bdd import open_terminal
import pytest

pytestmark = needs_glia


def test_a_blank_line_separates_the_fields(open_terminal, home):
    write_config(home)
    t = open_page(open_terminal)
    left = [left_panel(t, i) for i, row in enumerate(t.screen()) if row.startswith("  :")]
    assert left[:8] == ["1 Container ID", "box1", "", "2 Repository URL", "https://example.com/org/proj.git", "",
                        "3 Commit hash", "abc1234"]


def test_labels_fields_buttons_and_results_are_styled(open_terminal):
    t = open_page(open_terminal)
    t.click("S Setup")
    t.wait("Enter a valid container ID")
    t.send("\x1b")                            # no highlight
    t.wait("Help: Click a field")
    frame = t.last()[0]
    for styled in ("\x1b[1mContainer ID", "\x1b[38;5;255;48;5;233m\x1b[3m (empty)", "\x1b[38;5;254;48;5;239m A Archive ",
                   "\x1b[1;38;5;16;48;5;117m S Setup ", "\x1b[1;38;5;208m[FAIL]"):
        assert styled in frame


def test_the_status_bar_is_colored_across_the_terminal(open_terminal):
    t = open_terminal(columns=200)
    t.wait("Health 100%")                    # the score is measured after the first frame is drawn
    row = next(line for line in t.last()[0].split("\r\n") if "NORMAL" in line)
    text = re.sub(r"\x1b\[[\d;]*m", "", row)
    assert len(text) == 200 and "Health 100%" in text and "Theme default" in text
    assert row.startswith("\x1b[0;38;5;250;48;5;236m")


def test_a_highlighted_field_has_one_color(open_terminal):
    t = open_page(open_terminal)
    t.send("\t")
    t.wait("Help: ID or name")
    row = t.last()[0].split("\r\n")[row_of(t, "1 Container ID") + 1]
    assert re.search(r"\x1b\[0;38;5;16;48;5;222m \(empty\) +\x1b\[0;38;5;252;48;5;234m", row)


@pytest.mark.parametrize("locale", [{"LC_ALL": "C.UTF-8"}, {"LC_ALL": "", "LC_CTYPE": "", "LANG": "en_US.utf8"}])
def test_panels_are_shaded_in_a_utf8_locale(open_terminal, locale):
    t = open_terminal(columns=100, rows=40, **locale)
    t.pick("C Container")
    screen = t.wait("Container Workspace")
    top = row_of(t, "Container Workspace")
    page = screen[top:-5]
    assert not any(line in row for row in page for line in "|│┌╭")     # no pipes
    assert page[1].rstrip().endswith("▒") and len(page[1].rstrip()) == 98
    assert any(set(row.strip()) == {"▒", " "} for row in page)           # the shadow below
    t.click("1 Container ID")
    t.send("box1")
    t.wait("box1")
    assert t.cursor() == (top + 2, 9)


def test_dialogs_are_shaded_too(open_terminal):
    t = open_terminal(columns=100, LC_ALL="C.UTF-8")
    t.pick("Q Quit")
    screen = t.wait("Leave glia")
    row = next(i for i, line in enumerate(screen) if "Leave glia" in line)
    assert "▒" in screen[row] and "│" not in screen[row]


def test_the_space_beside_a_highlighted_button_keeps_the_panels_color(open_terminal):
    t = open_terminal(columns=100, LC_ALL="C.UTF-8")
    t.pick("C Container")
    t.click("A Archive")
    t.wait("Enter a valid")
    row = next(line for line in t.last()[0].split("\r\n") if " A Archive " in line)
    after = row[row.index(" A Archive ") + len(" A Archive "):]
    assert after.startswith("\x1b[0;38;5;252;48;5;234m\x1b[38;5;254;48;5;236m")


def test_piped_output_stays_plain(home):
    out = glia(home, "status", stdin="C\nS\nq\nq\n").stdout
    page = out[out.rindex("+- Container Workspace"):]
    page = page[:page.index("[1-4] Edit")]
    assert "\x1b" not in page and "[FAIL] Enter a valid container ID" in page
