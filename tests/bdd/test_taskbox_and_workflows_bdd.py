"""BDD scenarios for the Taskbox (J) and the Workflows (Z): adding the tasks of a workflow
template to the Taskbox, and changing the unit and the time frames of tasks.

Scripted scenarios type lines into a piped dashboard, and read the Taskbox's file. Terminal
scenarios click, drag and right-click in a pseudo-terminal."""
import re
import time

from bdd_support import home, glia, needs_glia
from test_mouse_bdd import open_terminal
import pytest

pytestmark = needs_glia

HOUR = 60


def dashboard(home, *keys):
    """Types each key as a line, then leaves the page and quits."""
    r = glia(home, "status", stdin="".join(k + "\n" for k in keys) + "q\nq\n", timeout=30)
    assert r.returncode == 0, r.stdout[-2000:]
    return r.stdout


def saved(home):
    """The unit, and each task by its id: done, start and end in minutes, where it came from, and its text."""
    unit, tasks = None, {}
    for line in (home / ".glia" / "workflow" / "taskbox.tasks").read_text().splitlines():
        fields = line.split("\t")
        if fields[0] == "unit":
            unit = fields[1]
        elif fields[0] == "task":
            tasks[int(fields[1])] = {"done": fields[2] == "1", "start": int(fields[3]), "end": int(fields[4]),
                                     "source": fields[5], "text": fields[6]}
    return unit, tasks


def length(task):
    return task["end"] - task["start"]


def local_minutes(year, month, day, hour, minute):
    return int(time.mktime((year, month, day, hour, minute, 0, 0, 0, -1))) // 60


# ------------------------------------------------------------- from a workflow ---
def test_a_stage_of_a_template_goes_to_the_taskbox_in_order(home):
    out = dashboard(home, "Z", "tpl:testing", "totaskbox:base", "q", "J")
    assert "Added 3 tasks of testing/baseline to the Taskbox" in out
    _, tasks = saved(home)
    assert [t["text"] for t in tasks.values()] == [
        "Build {repo} from {path}",
        "Run the existing {repo} test suite at {commit} and record the results",
        "Record the failing and flaky {repo} tests"]
    assert all(t["source"] == "workflow testing/baseline" for t in tasks.values())
    # One unit each, one after another.
    ordered = list(tasks.values())
    assert all(length(t) == HOUR for t in ordered)
    assert ordered[1]["start"] == ordered[0]["end"] and ordered[2]["start"] == ordered[1]["end"]


def test_a_stage_adds_only_what_isnt_there_yet(home):
    out = dashboard(home, "Z", "tpl:feature", "totaskbox:dev:2", "totaskbox:dev", "totaskbox:dev")
    assert 'Added "Update the {repo} documentation for the feature" of feature/development' in out
    assert 'Added "Implement the feature on {branch}" of feature/development' in out
    assert "Those tasks are in the Taskbox already" in out
    _, tasks = saved(home)
    assert sorted(t["text"] for t in tasks.values()) == ["Implement the feature on {branch}",
                                                         "Update the {repo} documentation for the feature"]


def test_a_chosen_task_can_be_added_again(home):
    dashboard(home, "Z", "tpl:merge", "totaskbox:prep:1", "totaskbox:prep:1")
    _, tasks = saved(home)
    assert [t["text"] for t in tasks.values()] == ["Update {branch} with the latest target branch"] * 2


def test_the_main_workflow_and_a_whole_template_can_be_added(home):
    dashboard(home, "Z", "totaskbox:req")
    _, tasks = saved(home)
    assert tasks and all(t["source"] == "workflow workflow/requirements" for t in tasks.values())
    out = dashboard(home, "Z", "tpl:assessment", "A", "y")
    assert "Added 8 tasks of assessment to the Taskbox" in out
    _, tasks = saved(home)
    assert sum(t["source"].startswith("workflow assessment/") for t in tasks.values()) == 8


def test_a_whole_template_waits_for_a_yes(home):
    out = dashboard(home, "Z", "tpl:assessment", "A", "n")
    assert "Added" not in out
    assert not (home / ".glia" / "workflow" / "taskbox.tasks").exists()


def test_unknown_stages_and_tasks_are_reported(home):
    out = dashboard(home, "Z", "tpl:feature", "totaskbox:nope", "totaskbox:dev:9")
    assert "No stage nope in feature" in out
    assert "No task 9 in that stage" in out
    assert not (home / ".glia" / "workflow" / "taskbox.tasks").exists()


def test_changed_templates_send_their_own_tasks(home):
    out = dashboard(home, "Z", "tpl:feature", "addtask:dev:Profile the hot path", "totaskbox:dev:3")
    assert 'Added "Profile the hot path" of feature/development' in out
    _, tasks = saved(home)
    assert [t["text"] for t in tasks.values()] == ["Profile the hot path"]


# ------------------------------------------------------------ units and length ---
@pytest.mark.parametrize("unit,minutes", [("minutes", 1), ("hours", HOUR), ("days", 24 * HOUR)])
def test_the_unit_sets_the_length_of_an_added_task_and_is_kept(home, unit, minutes):
    dashboard(home, "J", f"unit:{unit}", "add:Write the spec")
    saved_unit, tasks = saved(home)
    assert saved_unit == unit and length(tasks[1]) == minutes
    out = dashboard(home, "J")                         # read again by another session
    assert f"Unit: {unit}" in out


def test_the_unit_buttons_and_u_cycle_the_units(home):
    out = dashboard(home, "J", "u", "u", "u")
    assert out.index("Time unit: days") < out.index("Time unit: minutes") < out.rindex("Time unit: hours")
    assert saved(home)[0] == "hours"
    assert "Unknown unit: weeks" in dashboard(home, "J", "unit:weeks")


def test_handles_move_by_units_and_shorten_an_hour_by_steps(home):
    dashboard(home, "J", "unit:hours", "add:Review")
    # Longer by hours; an hour or less is shortened by 15 minutes, and never below that.
    for key, expected in [("end:1:+2", 3 * HOUR), ("end:1:-1", 2 * HOUR), ("end:1:-1", HOUR), ("end:1:-1", 45),
                          ("start:1:+1", 30), ("start:1:+1", 15), ("end:1:-1", 15), ("start:1:-1", 75)]:
        dashboard(home, "J", key)
        assert length(saved(home)[1][1]) == expected, key
    assert "Task 1 is as it was" in dashboard(home, "J", "end:1:-9", "end:1:-9", "end:1:-9", "end:1:-9")
    # The whole task moves, and keeps its length.
    before = saved(home)[1][1]
    dashboard(home, "J", "move:1:+2")
    after = saved(home)[1][1]
    assert after["start"] == before["start"] + 2 * HOUR and length(after) == length(before)


def test_a_length_can_be_given_in_units_or_with_a_suffix(home):
    dashboard(home, "J", "unit:hours", "add:Plan")
    for given, expected in [("90m", 90), ("2", 2 * HOUR), ("1.5", 90), ("1h30m", 90), ("2d", 2 * 24 * HOUR), ("45m", 45)]:
        dashboard(home, "J", f"len:1:{given}")
        assert length(saved(home)[1][1]) == expected, given
    out = dashboard(home, "J", "len:1:soon", "len:1:0")
    assert "Not a length: soon" in out and "Not a length: 0" in out
    assert length(saved(home)[1][1]) == 45


def test_a_start_can_be_set_and_the_length_is_kept(home):
    dashboard(home, "J", "unit:hours", "add:Ship", "len:1:90m", "at:1:2030-01-05 09:30")
    task = saved(home)[1][1]
    assert task["start"] == local_minutes(2030, 1, 5, 9, 30) and length(task) == 90
    out = dashboard(home, "J")
    assert "2030-01-05 09:30 .. 11:00" in out and "1h 30m" in out
    out = dashboard(home, "J", "at:1:25:00")
    assert "Unable to start task 1 at 25:00" in out


def test_days_are_counted_and_shown_by_the_day(home):
    dashboard(home, "J", "unit:days", "add:Migrate", "at:1:2030-03-02", "end:1:+2")
    task = saved(home)[1][1]
    assert length(task) == 3 * 24 * HOUR
    out = dashboard(home, "J")
    assert "2030-03-02 .. 2030-03-04" in out and "3d" in out


def test_a_task_that_doesnt_exist_is_reported(home):
    out = dashboard(home, "J", "end:7:+1", "len:7:1h", "done:7")
    assert out.count("No task 7") >= 2


# -------------------------------------------------------------- in a terminal ---
def open_taskbox(open_terminal, *tasks):
    t = open_terminal(rows=40, columns=130)
    t.pick("J Taskbox")
    t.wait("Timeline")
    for text in tasks:
        t.send(f"add:{text}\r")
        t.wait(text)
    return t


def row_with(t, *texts):
    screen = t.screen()
    return next(i for i, line in enumerate(screen) if all(text in line for text in texts)), screen


def bar(t, label):
    """The row of a task's bar on the timeline, and the columns of its start and end handles.
    With line drawing the handles are heavy bars, and in plain text [ and ]."""
    for row, line in enumerate(t.screen()):
        if label in line and "\u2503" in line:
            return row, line.index("\u2503"), line.rindex("\u2503")
        if label in line and "|[" in line:
            start = line.index("|[") + 1
            return row, start, line.index("]", start)
    raise AssertionError("\n".join(t.screen()))


def test_clicking_a_unit_changes_the_timeline(open_terminal, home):
    t = open_taskbox(open_terminal, "Write the spec")
    t.click("minutes")
    t.wait("Unit: minutes")
    t.wait("in minutes")
    assert saved(home)[0] == "minutes"
    t.click("days")
    t.wait("in days")


def test_dragging_the_end_handle_makes_a_task_longer(open_terminal, home):
    t = open_taskbox(open_terminal, "Write the spec")
    columns = int(re.search(r"1h = (\d+) cols", "\n".join(t.screen())).group(1))
    row, _, end = bar(t, "1 Write the spec")
    t.send(f"\x1b[<0;{end + 1};{row + 1}M")
    t.send(f"\x1b[<32;{end + 1 + columns};{row + 1}M")
    t.wait("Let go to set task 1")                             # shown while the button is down
    t.send(f"\x1b[<32;{end + 1 + 2 * columns};{row + 1}M")
    t.send(f"\x1b[<0;{end + 1 + 2 * columns};{row + 1}m")
    t.wait("3h")
    assert length(saved(home)[1][1]) == 3 * HOUR


def test_dragging_the_bar_moves_a_task_and_keeps_its_length(open_terminal, home):
    t = open_taskbox(open_terminal, "Write the spec")
    before = saved(home)[1][1]
    columns = int(re.search(r"1h = (\d+) cols", "\n".join(t.screen())).group(1))
    row, start, _ = bar(t, "1 Write the spec")
    middle = start + 2
    t.send(f"\x1b[<0;{middle + 1};{row + 1}M")
    t.send(f"\x1b[<0;{middle + 1 + columns};{row + 1}m")
    t.wait("Task 1: 1h")
    after = saved(home)[1][1]
    assert after["start"] == before["start"] + HOUR and length(after) == HOUR


def test_keys_shorten_an_hour_and_lengthen_by_units(open_terminal, home):
    t = open_taskbox(open_terminal, "Write the spec")
    t.send("<\r")
    t.wait("45m")
    t.send("<\r")
    t.wait("30m")
    t.send(">\r")
    t.wait("1h 30m")
    assert length(saved(home)[1][1]) == 90


def test_the_plus_on_a_workflow_row_adds_it(open_terminal, home):
    t = open_terminal(rows=40, columns=130)
    t.pick("Z Workflows")
    t.send("tpl:feature\r")
    t.wait("Workflow Template: feature")
    row, screen = row_with(t, "Design the change")
    t.mouse(0, row, screen[row].rindex(" + ") + 1)
    t.wait("Added \"Design the change against {repo} at {commit}\"")
    row, screen = row_with(t, "Design the change")
    assert " + " not in screen[row]                            # marked as in the Taskbox instead
    row, screen = row_with(t, "development (dev)")
    t.mouse(0, row, screen[row].rindex(" + ") + 1)
    t.wait("2 in the Taskbox")
    assert [task["source"] for task in saved(home)[1].values()] == ["workflow feature/design"] + ["workflow feature/development"] * 2


def test_a_right_click_on_a_task_offers_the_taskbox(open_terminal, home):
    t = open_terminal(rows=40, columns=130)
    t.pick("Z Workflows")
    t.send("tpl:feature\r")
    t.wait("Workflow Template: feature")
    row, screen = row_with(t, "Add tests covering the feature")
    t.mouse(2, row, screen[row].index("Add tests") + 2)
    t.wait("Add to Taskbox")
    t.send("t")
    t.wait("Added \"Add tests covering the feature\" of feature/test")
    assert [task["text"] for task in saved(home)[1].values()] == ["Add tests covering the feature"]


def test_the_taskbox_opens_the_workflows(open_terminal):
    t = open_taskbox(open_terminal)
    t.click("From Workflows")
    t.wait("Workflow Template: workflow")
