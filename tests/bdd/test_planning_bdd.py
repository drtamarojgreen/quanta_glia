"""BDD scenarios for the Planning panel (0: Plan) and concurrent human + agent editing."""
import sys
import time

import pytest
from bdd_support import glia, home, needs_glia

pytestmark = needs_glia


def plan_session(home, *keys, timeout=20):
    r = glia(home, "status", stdin="0\n" + "".join(k + "\n" for k in keys) + "q\nq\n", timeout=timeout)
    assert r.returncode == 0, r.stdout[-2000:]
    return r.stdout


def test_planning_defaults_to_workflow_file_outside_repo(home):
    out = plan_session(home, "add:- [ ] Human goal")
    expected = home / ".glia" / "workflow" / "workflow.md"
    assert expected.is_file()
    assert str(expected) in out
    assert "- [ ] Human goal" in expected.read_text()
    assert not (home / "PLAN.md").exists()


def test_concurrent_human_and_agent_edits_merge_without_lock(home):
    target = home / ".glia" / "workflow" / "workflow.md"
    r1 = glia(home, "plan", "append", "--actor=agent-1", "--note=planning", "--text=- [ ] Agent step")
    assert r1.returncode == 0, r1.stderr

    out = plan_session(home, "set:1:# Joint Plan", "add:- [ ] Human step")
    assert "Shared Planning Editor" in out
    assert "agent-1" in out
    assert "planning" in out

    content = target.read_text()
    assert "# Joint Plan" in content
    assert "- [ ] Agent step" in content
    assert "- [ ] Human step" in content

    collab_root = home / ".glia" / "collab"
    lock_files = list(collab_root.rglob("*.lock")) if collab_root.exists() else []
    assert lock_files == []


def test_direct_external_file_write_merges_with_human_edits(home):
    target = home / ".glia" / "workflow" / "workflow.md"
    plan_session(home, "set:1:# Base Plan", "add:- [ ] Original task")

    # External agent edits the shared file directly without invoking glia plan
    existing = target.read_text()
    target.write_text(existing + "- [ ] Direct external agent addition\n")

    out = plan_session(home, "r", "set:1:# Human Updated Plan", "w")
    assert "Shared Planning Editor" in out
    final_text = target.read_text()
    assert "# Human Updated Plan" in final_text
    assert "- [ ] Original task" in final_text
    assert "- [ ] Direct external agent addition" in final_text


@pytest.mark.parametrize("resolution,expect_human,expect_agent", [
    ("c:human", True, False),
    ("c:agent", False, True),
    ("c:both", True, True),
])
def test_concurrent_conflict_resolution_choices(home, resolution, expect_human, expect_agent):
    target = home / ".glia" / "workflow" / "workflow.md"
    plan_session(home, "set:1:# Initial Title")
    base = home / "base.md"
    revised = home / "revised.md"
    base.write_text(target.read_text())

    plan_session(home, "set:1:# Human Title")
    revised.write_text("# Agent Title\n\n- [ ] Goal\n\n")
    patch_res = glia(home, "plan", "patch", str(target), f"--base={base}", f"--to={revised}", "--actor=agent-2")
    assert patch_res.returncode != 0 or "CONFLICTS=1" in patch_res.stdout
    raw_after_patch = target.read_text()
    assert "# Human Title" in raw_after_patch and "# Agent Title" in raw_after_patch
    assert "<<<<<<<" not in raw_after_patch and ">>>>>>>" not in raw_after_patch

    out = plan_session(home, resolution)
    assert "OVERLAP (1)" in out
    assert "H!" in out and "A!" in out
    assert "resolve conflict" in out
    merged = target.read_text()
    assert ("# Human Title" in merged) == expect_human
    assert ("# Agent Title" in merged) == expect_agent
    assert "<<<<<<<" not in merged


def test_plan_cli_subcommands_and_cursor_presence(home):
    target = home / ".glia" / "workflow" / "workflow.md"
    assert glia(home, "plan", "append", "--actor=codex", "--text=- [ ] Task one").returncode == 0
    assert glia(home, "plan", "insert", "--line=2", "--actor=codex", "--text=## Milestones").returncode == 0
    assert glia(home, "plan", "edit", "--line=2", "--actor=codex", "--text=## Release Milestones").returncode == 0
    assert glia(home, "plan", "cursor", "--line=2", "--actor=codex", "--note=refining milestones").returncode == 0

    read_out = glia(home, "plan", "read")
    assert read_out.returncode == 0
    assert "2: ## Release Milestones" in read_out.stdout

    status_out = glia(home, "plan", "status")
    assert status_out.returncode == 0
    assert "PRESENCE codex line=2 mode=editing" in status_out.stdout
    assert "refining milestones" in status_out.stdout

    panel_out = plan_session(home)
    assert "codex L2" in panel_out
    assert "refining milestones" in panel_out

    assert glia(home, "plan", "remove", "--line=2", "--actor=codex").returncode == 0
    assert "## Release Milestones" not in target.read_text()


def test_plan_cli_rejects_invalid_arguments(home):
    bad_line = glia(home, "plan", "edit", "--line=0", "--text=oops")
    assert bad_line.returncode != 0
    missing_text = glia(home, "plan", "append")
    assert missing_text.returncode != 0
    unknown_action = glia(home, "plan", "nonexistent")
    assert unknown_action.returncode != 0


def test_planning_buffer_undo_redo_live_toggle_and_file_switch(home):
    custom_plan = home / "custom_plan.md"
    out = plan_session(
        home,
        f"file:{custom_plan}",
        "set:1:# Custom Plan",
        "add:- [ ] Step 1",
        "add:- [ ] Step 2",
        "del:6",
        "u",
        "y",
        "a",
        "a",
    )
    assert str(custom_plan) in out
    assert custom_plan.is_file()
    text = custom_plan.read_text()
    assert "# Custom Plan" in text
    assert "- [ ] Step 1" in text

    # Selected plan path persists in state.json across sessions
    reopened = plan_session(home)
    assert str(custom_plan) in reopened
    assert "Recent Activity:" in reopened


@pytest.mark.skipif(sys.platform == "win32", reason="PTY harness requires POSIX termios/pty")
def test_planning_realtime_concurrent_updates_in_pty(home):
    from test_mouse_bdd import Terminal

    term = Terminal(home, rows=36, columns=115)
    try:
        term.wait("Dashboard")
        term.send("0\r")
        term.wait("Shared Planning Editor")

        # Enter live multi-line editing mode and type while an agent edits concurrently
        term.send("i\r")                     # a key of the page is entered with Enter
        term.wait("EDITING")
        term.send("Human live typing")

        # Concurrent agent appends a line and moves cursor while human stays in live edit mode
        r1 = glia(home, "plan", "append", "--actor=live-agent", "--note=co-authoring", "--text=- [ ] Live agent entry")
        assert r1.returncode == 0, r1.stderr
        r2 = glia(home, "plan", "cursor", "--line=5", "--actor=live-agent", "--note=co-authoring")
        assert r2.returncode == 0, r2.stderr

        # Without the human pressing another key, the 80ms idle poll merges and renders the agent edit live
        deadline = time.time() + 5.0
        seen_live = False
        while time.time() < deadline:
            term.pump(0.1)
            screen_text = "\n".join(term.screen())
            if "Live agent entry" in screen_text and "live-agent" in screen_text:
                seen_live = True
                break
        assert seen_live, "\n".join(term.screen())
    finally:
        term.close()
