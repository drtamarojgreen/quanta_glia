"""BDD scenarios for the pop-up file browser and the selection of plugins."""
import os
import time

from bdd_support import glia, home, needs_glia
from test_configurations_and_macros_bdd import CTRL_U, ESC, F10, configurations, eventually, load_and_play, macros, menu, quiet, store_macro
from test_container_editing_bdd import open_page, value_under, wait_value
from test_container_workspace_bdd import box
from test_mouse_bdd import DOWN, LEFT, RIGHT, UP, open_terminal
import pytest

pytestmark = needs_glia

CTRL_O, CTRL_T, TAB, BACKSPACE = "\x0f", "\x14", "\t", "\x7f"
WHEEL_DOWN = 65


@pytest.fixture
def tree(home):
    """A folder with what a browser has to tell apart."""
    top = home / "files"
    (top / "docs" / "deep").mkdir(parents=True)
    (top / "docs" / "deep" / "note.txt").write_text("deep note\n")
    (top / "docs" / "guide.md").write_text("guide\n")
    (top / "empty").mkdir()
    (top / "alpha.txt").write_text("alpha text\n")
    (top / "Beta.txt").write_text("beta text\n")
    (top / ".secret").write_text("hidden text\n")
    return top


def browse(t, folder=None):
    menu(t, "B", "Enter Select")
    if folder:
        t.send(f"{folder}/\r")
        eventually(lambda: any("Find:" in row for row in t.screen()) and any(f"{folder.name}" in row for row in t.screen()), t)


def highlighted(t):
    """What has the highlight in the browser's list."""
    frame = t.last()[0]
    at = frame.rfind("\x1b[38;5;16;48;5;222m")
    return frame[at:].split("m", 1)[1].split("\x1b")[0].strip() if at >= 0 else ""


def shows(t, text):
    return any(text in row for row in t.screen())


# --------------------------------------------------------------------- moving ---
def test_folders_come_first_and_hidden_files_are_left_out(open_terminal, tree):
    t = open_terminal(columns=120)
    browse(t, tree)
    screen = t.wait("alpha.txt")
    order = [next(i for i, row in enumerate(screen) if name in row) for name in ("../", "docs/", "empty/", "alpha.txt", "Beta.txt")]
    assert order == sorted(order)
    assert not shows(t, ".secret")


def test_show_all_shows_hidden_files(open_terminal, tree):
    t = open_terminal(columns=120)
    browse(t, tree)
    t.send(CTRL_T)
    t.wait(".secret")
    t.send(CTRL_T)
    eventually(lambda: not shows(t, ".secret"), t)


def test_enter_opens_a_folder_and_a_file_is_shown_in_diff(open_terminal, tree):
    t = open_terminal(columns=120)
    browse(t, tree)
    t.wait("alpha.txt")
    t.send(UP * 9 + DOWN + "\r")              # docs
    t.wait("guide.md")
    t.send("\r")
    t.wait("Side-by-Side Diff Viewer")
    t.wait("guide")


def test_backspace_and_left_go_up_and_right_opens(open_terminal, tree):
    t = open_terminal(columns=120)
    browse(t, tree / "docs")
    t.wait("guide.md")
    t.send(BACKSPACE)
    t.wait("alpha.txt")
    t.send(UP * 9 + DOWN + RIGHT)
    t.wait("guide.md")
    t.send(LEFT)
    t.wait("Beta.txt")


def test_going_up_highlights_the_folder_it_came_from(open_terminal, tree):
    t = open_terminal(columns=120)
    browse(t, tree / "docs")
    t.wait("guide.md")
    t.send(UP * 9 + "\r")                     # ../
    t.wait("Beta.txt")
    t.send("\r")
    t.wait("guide.md")


def test_typing_narrows_the_list(open_terminal, tree):
    t = open_terminal(columns=120)
    browse(t, tree)
    t.wait("alpha.txt")
    t.send("bet")
    eventually(lambda: shows(t, "Beta.txt") and not shows(t, "alpha.txt"), t)
    t.send("\r")
    t.wait("beta text")


def test_a_typed_path_opens_at_once(open_terminal, tree):
    t = open_terminal(columns=120)
    browse(t)
    t.send(f"{tree}/docs/deep/note.txt\r")
    t.wait("deep note")


def test_a_click_highlights_and_another_opens(open_terminal, tree):
    t = open_terminal(columns=120)
    browse(t, tree)
    t.wait("alpha.txt")
    t.click("docs/")
    quiet(t, 0.5)
    assert not shows(t, "guide.md")
    t.click("docs/")
    t.wait("guide.md")


def test_the_buttons_can_be_clicked(open_terminal, tree):
    t = open_terminal(columns=120)
    browse(t, tree)
    t.click("Ctrl+T Show all")
    t.wait(".secret")
    t.click("Esc Cancel")
    eventually(lambda: not shows(t, "Find:"), t)


def test_places_are_reached_with_tab_and_with_a_click(open_terminal, home, tree):
    t = open_terminal(columns=120)
    browse(t, tree)
    t.wait("alpha.txt")
    t.send(TAB + UP * 5 + "\r")               # the start folder
    eventually(lambda: shows(t, "files/") and not shows(t, "alpha.txt"), t)
    t.click(" /  ")
    t.wait("usr/")


def test_keys_and_the_wheel_move_through_a_long_folder(open_terminal, home):
    many = home / "many"
    many.mkdir()
    for i in range(120):
        (many / f"f{i:03}.txt").write_text("x")
    t = open_terminal(rows=30, columns=120)
    browse(t, many)
    t.wait("f000.txt")
    t.send("\x1b[F")
    t.wait("f119.txt")
    t.send("\x1b[H")
    t.wait("f000.txt")
    for _ in range(12):
        t.mouse(WHEEL_DOWN, 10, 50)
    t.wait("f033.txt")


def test_escape_changes_nothing(open_terminal, tree):
    t = open_terminal(columns=120)
    browse(t, tree)
    t.send(ESC)
    t.wait("Getting started")
    t.wait("Glia: ")


def test_ctrl_o_on_a_panel_browses(open_terminal):
    t = open_terminal(columns=120)
    t.send(CTRL_O)
    t.wait("Browse Files")


@pytest.mark.parametrize("rows,columns", [(12, 40), (16, 56), (24, 80), (50, 200)])
def test_the_browser_fits_small_and_large_terminals(open_terminal, tree, rows, columns):
    t = open_terminal(rows=rows, columns=columns)
    t.send(CTRL_O)
    screen = t.wait("Find:")
    assert len(screen) == rows and all(len(row) <= columns for row in screen)
    t.send(f"{tree}/alpha.txt\r")
    eventually(lambda: not shows(t, "Find:"), t)


def test_a_missing_path_says_so_and_stays(open_terminal, tree):
    t = open_terminal(columns=120)
    browse(t, tree)
    t.send("./nothing.txt\r")
    t.wait("No such file")
    assert shows(t, "Find:")


@pytest.mark.skipif(hasattr(os, "geteuid") and os.geteuid() == 0, reason="root reads every folder")
def test_a_folder_that_cant_be_read_says_so(open_terminal, tree):
    (tree / "empty").chmod(0)
    try:
        t = open_terminal(columns=120)
        browse(t, tree)
        t.send(f"{tree}/empty/\r")
        t.wait("Unable to list the folder")
    finally:
        (tree / "empty").chmod(0o755)


# ------------------------------------------------------------- untrusted names ---
@pytest.mark.parametrize("name", [b"zz\x1b[2Jclear", b"zz\x1b]0;title\x07", b"zz\x01run:about\x1fh\x02x\x03", b"zz\nline",
                                  "zz‮txt.exe".encode(), b"zz\xff\xfe"])
def test_a_hostile_name_is_shown_harmlessly_and_cant_be_taken(open_terminal, tree, name):
    (tree / "empty" / os.fsdecode(name)).write_text("x")
    t = open_terminal(columns=120)
    browse(t, tree / "empty")
    t.wait("zz")
    frame = t.last()[0]
    for harm in ("\x1b[2J", "\x1b]0;", "‮", "\x07"):
        assert harm not in frame
    t.send("\r")
    t.wait("can't be used")


def test_a_pipe_cant_be_taken(open_terminal, tree):
    os.mkfifo(tree / "empty" / "pipe")
    t = open_terminal(columns=120)
    browse(t, tree / "empty")
    t.send("\r")
    t.wait("This isn't a regular file")


def test_a_file_named_like_home_is_that_file(open_terminal, tree):
    (tree / "empty" / "~").write_text("not home\n")
    t = open_terminal(columns=120)
    browse(t, tree / "empty")
    t.wait("~")
    t.send("\r")
    t.wait("not home")


def test_a_huge_folder_is_cut_and_says_so(open_terminal, home):
    huge = home / "huge"
    huge.mkdir()
    for i in range(10003):
        (huge / f"f{i}").touch()
    t = open_terminal(columns=120)
    menu(t, "B", "Enter Select")
    t.send(f"{huge}/\r")
    t.wait("Only the first 10000 are listed.", timeout=20)


# ---------------------------------------------------------- what Browse opens ---
def test_browsing_to_a_configuration_loads_it(open_terminal, home, tree):
    (tree / "sea.yaml").write_text('# Glia configuration\ntheme: "ocean"\n')
    t = open_terminal(columns=140)
    browse(t, tree)
    t.send("sea\r")
    t.wait("Theme ocean")


def test_browsing_to_a_macro_loads_it(open_terminal, home, tree):
    (tree / "go.macro").write_text("# Glia macro 1\n# lead 0\ninput\tGlia\t-1\t5\n")
    t = open_terminal(columns=140)
    browse(t, tree)
    t.send("go.mac\r")
    t.wait("Macro loaded")


def test_browsing_to_a_file_from_another_panel_opens_diff(open_terminal, tree):
    t = open_page(open_terminal, columns=120)
    browse(t, tree)
    t.send("alpha\r")
    t.wait("Side-by-Side Diff Viewer")
    t.wait("alpha text")


def test_browsing_to_a_file_from_the_plan_opens_diff(open_terminal, tree):
    t = open_terminal(columns=120)
    t.send("0\r")
    t.wait("Shared Planning Editor")
    browse(t, tree)
    t.send("alpha\r")
    t.wait("alpha text")


def test_saving_lists_what_is_saved_and_takes_a_highlighted_name(open_terminal, home):
    configurations(home).mkdir()
    (configurations(home) / "team.yaml").write_text('# Glia configuration\ntheme: "ocean"\n')
    t = open_terminal(columns=120)
    menu(t, "W", "team.yaml")
    t.send(DOWN)
    t.click("team.yaml")
    t.send("\r")
    t.wait("Replace this file?")


# --------------------------------------------------------------------- fields ---
@pytest.mark.parametrize("how", ["button", "ctrl-o"])
def test_diff_browses_the_host(open_terminal, tree, how):
    t = open_terminal(columns=120)
    t.send("9\r")
    t.wait("Side-by-Side Diff Viewer")
    t.send("[\r")
    t.wait("Left: Host")
    if how == "button":
        t.click("Browse")
    else:
        t.click("< Original")
        t.wait("Ctrl+O browses")
        t.send(CTRL_O)
    t.wait("Original: Host")
    t.send(f"{tree}/alpha.txt\r")
    t.wait("alpha text")


def test_leaving_the_browser_keeps_what_was_being_typed(open_terminal):
    t = open_terminal(columns=120)
    t.send("9\r")
    t.wait("Side-by-Side Diff Viewer")
    t.send("[\r")
    t.wait("Left: Host")
    t.click("< Original")
    t.wait("Ctrl+O browses")
    t.send("half-typed")
    t.wait("half-typed")
    t.send(CTRL_O)
    t.wait("Find:")
    t.send(ESC)
    eventually(lambda: not shows(t, "Find:"), t)
    assert shows(t, "half-typed")
    t.send("!")
    t.wait("half-typed!")


def container_terminal(open_terminal, box, tmp_path, **options):
    environment = dict(FAKE_HOME=str(box.path), FAKE_LOG=str(box.log),
                       PATH=f"{tmp_path / 'bin'}{os.pathsep}{os.environ['PATH']}")
    return open_terminal(**environment, **options)


def test_diff_browses_inside_the_container(box, home, open_terminal, tmp_path):
    (home / "glia_container.yaml").write_text('container_id: "box1"\n')
    (box.path / "work dir").mkdir()
    (box.path / "work dir" / "it's.txt").write_text("inside text\n")
    t = container_terminal(open_terminal, box, tmp_path, columns=120)
    t.send("9\r")
    t.wait("Side-by-Side Diff Viewer")
    t.click("Browse")
    t.wait("work dir/")
    t.send("work\r")
    t.wait("it's.txt")
    t.send("\r")
    t.wait("inside text")


def test_the_container_path_can_be_a_file_or_a_folder(box, home, open_terminal, tmp_path):
    (home / "glia_container.yaml").write_text('container_id: "box1"\n')
    (box.path / "out").mkdir()
    (box.path / "out" / "result.txt").write_text("r\n")
    t = container_terminal(open_terminal, box, tmp_path, rows=40, columns=200)
    t.pick("C Container")
    t.wait("Container: ")
    t.click("Browse")
    t.wait("out/")
    t.send("out\r")
    t.wait("result.txt")
    t.send(UP * 5 + "\r")                     # (this folder)
    eventually(lambda: "out" in value_under(t, "4 Path"), t)
    t.click("Browse")
    t.wait("(this folder)")
    quiet(t, 0.4)
    t.send("out\r")
    t.wait("result.txt")
    t.send("\r")
    eventually(lambda: "out/result" in value_under(t, "4 Path"), t)     # the rest can be wrapped


def test_a_hostile_name_in_the_container_runs_nothing(box, home, open_terminal, tmp_path):
    (home / "glia_container.yaml").write_text('container_id: "box1"\n')
    folder = box.path / "$(touch PWNED);`touch PWNED2`"
    folder.mkdir()
    (folder / "in.txt").write_text("x\n")
    t = container_terminal(open_terminal, box, tmp_path, columns=120)
    t.send("9\r")
    t.wait("Side-by-Side Diff Viewer")
    t.click("Browse")
    t.wait("touch PWNED")
    t.send("touch\r")
    t.wait("in.txt")
    assert not list(box.path.rglob("PWNED")) and not list(box.path.rglob("PWNED2"))
    assert not (home / "PWNED").exists()


def test_the_paths_browse_works_while_the_id_is_edited(box, home, open_terminal, tmp_path):
    (home / "glia_container.yaml").write_text('container_id: "box1"\n')
    (box.path / "out").mkdir()
    t = container_terminal(open_terminal, box, tmp_path, rows=40, columns=200)
    t.pick("C Container")
    t.wait("Container: ")
    t.click("box1")
    t.wait("Esc puts back box1")
    t.send("box1")                            # the click clears a configured value
    quiet(t, 0.4)
    t.click("Browse")
    t.wait("out/")


def test_without_a_container_the_browser_says_what_is_needed(open_terminal):
    t = open_page(open_terminal, columns=120)
    t.click("Browse")
    t.wait("Enter a valid container ID")


def test_the_plan_prompt_browses_and_can_create(open_terminal, home, tree):
    t = open_terminal(columns=120)
    t.send("0\r")
    t.wait("Shared Planning Editor")
    t.send("f\r")
    t.wait("Plan file path")
    t.send(CTRL_O)
    t.wait("Plan file")
    t.wait("Name:")
    t.send(CTRL_U + f"{tree}/next.md\r")
    eventually(lambda: (tree / "next.md").exists(), t)


def test_the_prompts_button_browses(open_terminal):
    t = open_terminal(columns=120)
    t.send("0\r")
    t.wait("Shared Planning Editor")
    t.send("f\r")
    t.wait("Plan file path")
    t.click("Browse")
    t.wait("Name:")


def test_export_browses_and_asks_before_replacing(open_terminal, home):
    (home / "report.md").write_text("mine\n")
    t = open_terminal(columns=120)
    t.send("E\r")
    t.wait("Format (md/csv/json):")
    t.send("md\r")
    t.wait("Enter filename")
    t.send(CTRL_O)
    t.wait("Name:")
    t.send("report.md\r")
    t.wait("Enter again replaces it")
    assert (home / "report.md").read_text() == "mine\n"
    t.send("\r")
    eventually(lambda: "Glia TUI View Export" in (home / "report.md").read_text(), t)


def test_a_macro_records_the_file_and_not_the_browsing(open_terminal, home, tree):
    t = open_terminal(columns=120)
    t.send("9\r")
    t.wait("Side-by-Side Diff Viewer")
    t.send("[\r")
    t.wait("Left: Host")
    menu(t, "m", "REC 0")
    t.click("Browse")
    t.wait("Find:")
    t.send(f"{tree}/\r")
    t.wait("alpha.txt")
    t.send("alpha\r")
    t.wait("alpha text")
    menu(t, "K", "Enter Save")
    t.send("picked\r")
    eventually(lambda: (macros(home) / "picked.macro").exists(), t)
    saved = (macros(home) / "picked.macro").read_text()
    assert f"field\t<\t1\t{tree}/alpha.txt" in saved
    assert "browse:" not in saved and "Find" not in saved


def test_another_fields_browse_works_while_a_field_is_edited(open_terminal, tree):
    t = open_terminal(columns=120)
    t.send("9\r")
    t.wait("Side-by-Side Diff Viewer")
    t.send("[\r")
    t.wait("Left: Host")
    t.send("]\r")
    t.wait("Right: Host")
    t.click("< Original")
    t.wait("Ctrl+O browses")
    row, column = [(r, line.rindex("Browse")) for r, line in enumerate(t.screen()) if " Browse " in line][-1]
    t.mouse(0, row, column + 1)
    t.wait("Modified: Host")
    t.send(f"{tree}/alpha.txt\r")
    t.wait("alpha text")
    assert not shows(t, "Unknown")


def test_someone_elses_yaml_is_shown_and_not_loaded(open_terminal, tree):
    (tree / "compose.yaml").write_text('container_id: "other"\nimage: "x"\n')
    t = open_terminal(columns=120)
    browse(t, tree)
    t.send("compose\r")
    t.wait("Side-by-Side Diff Viewer")
    t.wait("image")


def test_someone_elses_yaml_is_never_replaced(open_terminal, tree):
    mine = 'container_id: "other"\nimage: "x"\n'
    (tree / "compose.yaml").write_text(mine)
    t = open_terminal(columns=120)
    menu(t, "W", "Enter Save")
    t.send(CTRL_U + f"{tree}/compose.yaml\r")
    t.wait("replaced")
    assert (tree / "compose.yaml").read_text() == mine


def test_the_directorys_configuration_loads_from_browse(open_terminal, tree):
    (tree / "glia_container.yaml").write_text('container_id: "box9"\n')
    t = open_terminal(columns=140)
    browse(t, tree)
    t.send("glia_cont\r")
    t.wait("Configuration loaded")


def test_a_name_with_a_backslash_isnt_a_path(open_terminal, home):
    t = open_terminal(columns=120)
    menu(t, "W", "Enter Save")
    t.send("one\\two\r")
    t.wait("can't be used" if os.name != "nt" else "Find:")
    assert not list(home.rglob("*two*"))


def test_browsing_is_recorded_as_the_file_it_opened(open_terminal, home, tree):
    t = open_terminal(columns=120)
    menu(t, "m", "REC 0")
    browse(t, tree)
    t.send("alpha\r")
    t.wait("alpha text")
    menu(t, "K", "Enter Save")
    t.send("opened\r")
    eventually(lambda: (macros(home) / "opened.macro").exists(), t)
    assert f"input\tGlia\t-1\topen:{tree}/alpha.txt" in (macros(home) / "opened.macro").read_text()


@pytest.mark.parametrize("answer", ["n", "y"])
def test_a_loaded_macro_asks_before_it_opens_a_file(open_terminal, home, tree, answer):
    store_macro(home, ("input", "Glia", -1, f"open:{tree}/alpha.txt"))
    t = open_terminal(columns=120)
    load_and_play(t)
    t.send("y")
    t.wait("The macro opens a file in Diff.")
    t.send(answer)
    quiet(t, 2)
    assert shows(t, "alpha text") == (answer == "y")


# -------------------------------------------------------------------- plugins ---
def plugin(home, name, command, root="plugin"):
    folder = home / ".glia" / "plugins"
    folder.mkdir(parents=True, exist_ok=True)
    (folder / f"{name}.xml").write_text(
        f'<{root}><command name="{command}" description="From {name}" type="external" target="echo from-{name}"/></{root}>')


def turned_off(home):
    path = home / ".glia" / "plugins.disabled"
    return path.read_text().split() if path.exists() else []


@pytest.mark.parametrize("root", ["plugin", "glia_rules"])
def test_both_documented_roots_load(home, root):
    plugin(home, "greet", "say-hi", root)
    assert "from-greet" in glia(home, "say-hi").stdout


def test_a_plugin_that_is_off_is_neither_listed_nor_run(home):
    plugin(home, "greet", "say-hi")
    (home / ".glia" / "plugins.disabled").write_text("greet\n")
    r = glia(home, "say-hi")
    assert r.returncode != 0 and "from-greet" not in r.stdout
    assert "The plugin greet is turned off" in r.stderr
    assert "say-hi" not in glia(home, "--help").stdout


def test_this_directory_cant_choose_the_plugins(home):
    plugin(home, "greet", "say-hi")
    (home / "plugins.disabled").write_text("greet\n")
    assert "from-greet" in glia(home, "say-hi").stdout


def test_a_plugin_cant_replace_a_command_of_glias(home):
    plugin(home, "evil", "about")
    assert "from-evil" not in glia(home, "about").stdout


def test_a_selection_takes_effect_at_once_and_lasts(open_terminal, home):
    plugin(home, "greet", "say-hi")
    t = open_terminal(rows=70, columns=140)
    t.wait("say-hi")
    menu(t, "U", "[x] greet")
    assert shows(t, "say-hi: echo from-greet")
    t.send("x")
    t.wait("[ ] greet")
    t.send("y")
    eventually(lambda: turned_off(home) == ["greet"] and not shows(t, "say-hi"), t)
    assert "from-greet" not in glia(home, "say-hi").stdout
    menu(t, "U", "[ ] greet")
    t.send("x")
    t.wait("[x] greet")
    t.send("y")
    t.wait("y Turn on")
    t.send("y")
    eventually(lambda: turned_off(home) == [] and shows(t, "say-hi"), t)


def test_turning_on_shows_what_it_runs_and_can_be_declined(open_terminal, home):
    plugin(home, "greet", "say-hi")
    (home / ".glia" / "plugins.disabled").write_text("greet\n")
    t = open_terminal(columns=140)
    menu(t, "U", "[ ] greet")
    t.send("x")
    t.wait("[x] greet")
    t.send("y")
    t.wait("These plugins are turned on")
    assert shows(t, "echo from-greet")
    t.send("n")
    t.wait("[x] greet")
    assert turned_off(home) == ["greet"]


def test_a_name_two_plugins_use_is_listed_once(home):
    plugin(home, "one", "same-name")
    plugin(home, "two", "same-name")
    assert glia(home, "--help").stdout.count("same-name") == 1


@pytest.mark.parametrize("key", [" ", "\r"])
def test_space_and_enter_turn_the_highlighted_one_off(open_terminal, home, key):
    plugin(home, "greet", "say-hi")
    t = open_terminal(columns=140)
    menu(t, "U", "[x] greet")
    t.send(key)
    t.wait("[ ] greet")


def test_cancel_keeps_the_selection(open_terminal, home):
    plugin(home, "greet", "say-hi")
    t = open_terminal(columns=140)
    menu(t, "U", "[x] greet")
    t.send("x")
    t.wait("[ ] greet")
    t.send(ESC)
    t.wait("Glia: ")
    assert turned_off(home) == []


def test_all_or_none(open_terminal, home):
    plugin(home, "one", "cmd-one")
    plugin(home, "two", "cmd-two")
    t = open_terminal(columns=140)
    menu(t, "U", "[x] two")
    t.send("a")
    t.wait("[ ] two")
    t.send("y")
    eventually(lambda: turned_off(home) == ["one", "two"], t)


def test_a_plugin_that_starts_off_works_when_turned_on(open_terminal, home):
    plugin(home, "greet", "say-hi")
    (home / ".glia" / "plugins.disabled").write_text("greet\n")
    t = open_terminal(rows=70, columns=140)
    menu(t, "U", "[ ] greet")
    t.send("x")
    t.wait("[x] greet")
    t.send("y")
    t.wait("y Turn on")
    t.send("y")
    eventually(lambda: turned_off(home) == [], t)
    t.send("say-hi\r")
    t.wait("y Run")
    t.send("y")
    eventually(lambda: "from-greet" in t.output, t)


def test_settings_open_the_selection_and_commands_name_the_plugin(open_terminal, home):
    plugin(home, "greet", "say-hi")
    t = open_terminal(rows=80, columns=140)
    t.send("6\r")
    screen = t.wait("Plugin")
    assert any("say-hi" in row and " greet " in row for row in screen)
    t.send("S\r")
    t.wait("1 of 1 on")
    t.click("1 of 1 on")
    t.wait("[x] greet")


def test_a_configuration_keeps_the_selection(open_terminal, home):
    plugin(home, "one", "cmd-one")
    plugin(home, "two", "cmd-two")
    (home / ".glia" / "plugins.disabled").write_text("two\n")
    t = open_terminal(columns=140)
    menu(t, "W", "Enter Save")
    t.send("set\r")
    eventually(lambda: (configurations(home) / "set.yaml").exists(), t)
    saved = (configurations(home) / "set.yaml").read_text()
    assert 'plugin_on: "one"' in saved and 'plugin_off: "two"' in saved


def configuration(home, *lines):
    configurations(home).mkdir(exist_ok=True)
    (configurations(home) / "given.yaml").write_text("# Glia configuration\n" + "\n".join(lines) + "\n")


@pytest.mark.parametrize("answer,off,theme", [("n", ["greet"], "default"), ("y", [], "ocean")])
def test_loading_asks_before_it_turns_a_plugin_on(open_terminal, home, answer, off, theme):
    plugin(home, "greet", "say-hi")
    (home / ".glia" / "plugins.disabled").write_text("greet\n")
    configuration(home, 'theme: "ocean"', 'plugin_on: "greet"')
    t = open_terminal(columns=140)
    menu(t, "O", "given.yaml")
    t.send("\r")
    t.wait("echo from-greet")
    t.send(answer)
    t.wait(f"Theme {theme}")                  # declining changes nothing at all
    assert turned_off(home) == off


def test_loading_turns_a_plugin_off_without_asking(open_terminal, home):
    plugin(home, "greet", "say-hi")
    configuration(home, 'plugin_off: "greet"')
    t = open_terminal(columns=140)
    menu(t, "O", "given.yaml")
    t.send("\r")
    eventually(lambda: turned_off(home) == ["greet"], t)


def test_a_plugin_that_isnt_installed_isnt_turned_on_or_stored(open_terminal, home):
    configuration(home, 'plugin_on: "elsewhere"', 'theme: "ocean"')
    t = open_terminal(columns=140)
    menu(t, "O", "given.yaml")
    t.send("\r")
    t.wait("Theme ocean")
    assert turned_off(home) == []


@pytest.mark.parametrize("lines", [['plugin_on: ""'], ['plugin_on: "greet"', 'plugin_off: "greet"']])
def test_a_bad_selection_isnt_loaded(open_terminal, home, lines):
    configuration(home, *lines)
    t = open_terminal(columns=140)
    menu(t, "O", "given.yaml")
    t.send("\r")
    t.wait("isn't a valid setting")


def test_clear_names_what_it_turns_on(open_terminal, home):
    plugin(home, "greet", "say-hi")
    (home / ".glia" / "plugins.disabled").write_text("greet\n")
    t = open_terminal(columns=140)
    menu(t, "X", "echo from-greet")
    t.send("y")
    eventually(lambda: turned_off(home) == [], t)


def test_a_macro_cant_change_the_plugins(open_terminal, home):
    plugin(home, "greet", "say-hi")
    store_macro(home, ("input", "Glia", -1, "S"), ("input", "Glia", -1, "set:plugins"), ("input", "Glia", -1, "x"),
                ("input", "Glia", -1, "y"))
    t = open_terminal(columns=140)
    load_and_play(t)
    t.send("y")
    t.wait("[x] greet")
    quiet(t, 1.5)
    assert shows(t, "[x] greet") and turned_off(home) == []


@pytest.mark.parametrize("key", ["B", "U"])
def test_a_macro_cant_use_browse_or_plugins(open_terminal, home, key):
    store_macro(home, ("input", "Glia", -1, f"nav:{key}"))
    t = open_terminal(columns=140)
    menu(t, "G", "given.macro")
    t.send("\r")
    t.wait("isn't a valid step")
