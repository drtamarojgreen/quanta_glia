"""BDD scenarios for the interactive dashboard (glia status, or glia with no command)."""
import re

from bdd_support import commit, git, glia, home, in_repo, make_clone, needs_glia
import pytest

pytestmark = needs_glia


def dashboard(home, *keys, timeout=20):
    """Sends one line per key, then quits. Fails rather than hangs if input runs out."""
    r = glia(home, "status", stdin="".join(k + "\n" for k in keys) + "q\n", timeout=timeout)
    assert r.returncode == 0, r.stdout[-2000:]
    return r.stdout


def test_plain_glia_opens_the_dashboard(home):
    r = glia(home, stdin="q\n")
    assert r.returncode == 0
    assert "Split-Pane Dashboard" in r.stdout
    assert "Glia Advanced TUI Dashboard" in r.stdout


def test_dashboard_lists_commands_and_starts_the_tutorial(home):
    out = dashboard(home)
    assert "* workflow" in out and "* about" in out
    assert "No notifications" in out
    assert "Step 1/7" in out and "Press [2]" in out
    assert "[NORMAL]" in out and "Theme: default" in out


@pytest.mark.parametrize("key,heading", [
    ("3", "Notifications History"),
    ("4", "Session Audit Trail"),
    ("5", "Data Tree Explorer"),
    ("6", "Installed Commands"),
    ("7", "System Changelog"),
    ("8", "Command History Search"),
    ("9", "Side-by-Side Diff Viewer"),
    ("S", "System Settings"),
    ("s", "System Settings"),
    ("A", "Health & Performance Analytics"),
    ("a", "Health & Performance Analytics"),
    ("!", "Threshold Alerts"),
    ("*", "System Benchmarks"),
])
def test_keys_switch_views(home, key, heading):
    assert heading in dashboard(home, key)


def test_workspace_view_shows_the_repositories(home):
    (home / "workspace").mkdir()
    make_clone(home / "workspace", "alpha")
    assert "Workspace Nodes Status" in dashboard(home, "2")
    assert re.search(r"alpha\s+main", dashboard(home, "2"))


def test_changelog_shows_builtin_release_notes_from_any_directory(home):
    out = dashboard(home, "7")
    assert "QuantaGlia Changelog" in out and "v1.1.0" in out
    (home / "CHANGELOG.md").write_text("# Local Changelog\n- Custom release note\n")
    assert "Custom release note" in dashboard(home, "7")


def test_explorer_shows_the_rules_tree(home):
    out = dashboard(home, "5")
    assert "[glia_rules]" in out
    assert "name=workflow" in out


def test_alerts_reflect_real_checks_and_can_be_acknowledged(home):
    out = dashboard(home, "!", "ack:CHK:Knowledge Base", "!")
    assert "CHK:Knowledge Base" in out
    assert "Acknowledged alert CHK:Knowledge Base" in out
    assert "ACK" in out

    (home / "knowledge_base").mkdir()
    (home / "audit.ledger").write_text("2026-12-14T00:00:00Z | INIT | kb | ok\n")
    assert "No open alerts." in dashboard(home, "!")


def test_analytics_reports_real_measurements_and_command_summary(home):
    glia(home, "about")
    out = dashboard(home, "2", "3", "4", "A")
    assert "Measurements" in out and "Session Depth" in out
    assert "Command History Summary" in out and "about" in out
    assert "OPTIMAL" not in out and "SHALLOW" not in out


def test_history_lists_what_was_typed(home):
    assert re.search(r"1\s+g\s*\n\s*2\s+8\s", dashboard(home, "g", "8"))


def test_breadcrumbs_keep_the_recent_views(home):
    out = dashboard(home, "1", "2", "3", "4", "1", "2", "3")
    assert "Dash > WS > Notif" in out


def test_undo_and_redo_move_through_visited_views(home):
    out = dashboard(home, "3", "4", "u", "r")
    assert out.rindex("Session Audit Trail") > out.index("Notifications History")
    # With nothing to undo or redo the view stays put.
    assert "Split-Pane Dashboard" in dashboard(home, "r", "u")


def test_yank_and_paste_restore_a_view(home):
    out = dashboard(home, "8", "y", "1", "p", "3")
    assert out.count("Command History Search") >= 3   # the view is back after pasting
    assert "Yanked view state" in out and "Pasted view state" in out


def test_paste_with_an_empty_clipboard_does_nothing(home):
    assert "Pasted view state" not in dashboard(home, "p")


@pytest.mark.parametrize("key,message", [
    ("+", "Pane resized: 85"), ("=", "Pane resized: 85"), ("-", "Pane resized: 75"),
    ("g", "Jump to Top"), ("G", "Jump to Bottom"),
    ("d", "Dense Mode"), ("b", "Bookmarked current view"), ("B", "Bookmarked current view"),
])
def test_keys_raise_notifications(home, key, message):
    assert message in dashboard(home, key)


def test_x_on_alerts_acknowledges_open_alert(home):
    out = dashboard(home, "!", "x")
    assert "Acknowledged alert CHK:" in out


def test_dense_mode_toggles_back(home):
    assert "Comfortable Mode" in dashboard(home, "D", "D")


def test_pane_width_is_saved_and_has_a_minimum(home):
    dashboard(home, "+")
    assert '"tui_pane_width": "85"' in (home / "state.json").read_text()
    out = dashboard(home, *(["-"] * 16))
    assert "Pane resized: 20" in out and "Pane resized: 15" not in out


def test_themes_cycle_and_persist(home):
    out = dashboard(home, *["T"] * 7)
    assert "Theme switched to high-contrast" in out
    assert "Theme switched to colorblind-safe" in out
    assert "Theme switched to default" in out
    dashboard(home, "T")
    assert "Theme: high-contrast" in dashboard(home)


@pytest.mark.parametrize("key", ["U", "t", "Y"])
def test_the_user_tenant_and_privacy_pages_are_gone(home, key):
    out = dashboard(home, key, "3", "h", "")
    assert f"Unknown command: {key}" in out
    for text in ("Tenant", "Privacy", "User Profile", "SSO", "Telemetry"):
        assert text not in out


def test_lock_requires_the_pin(home):
    out = dashboard(home, "l", "7890", "0000", "7890", "S")
    assert "GLIA SESSION LOCKED" in out
    assert "Invalid PIN" in out
    assert "Session unlocked" in out
    assert "(set in memory)" in out
    assert "7890" not in out.split("System Settings")[1]
    assert "7890" not in (home / "state.json").read_text()


def test_notifications_key_shows_severities(home):
    # INFO, SUCCESS, WARNING
    out = dashboard(home, "g", "b", "L", "4321", "4321", "n", "")
    for severity in ("INFO", "SUCCESS", "WARNING"):
        assert severity in out


def test_cheat_sheet(home):
    assert "Keyboard Cheat Sheet" in dashboard(home, "h", "")


def test_macro_records_and_replays_actions(home):
    out = dashboard(home, "m", "7", "m", "1", "M")
    assert "Macro recording started" in out
    assert "Macro stopped (1 steps)" in out
    assert "Replaying macro (1 steps)" in out
    assert out.count("QuantaGlia Changelog") >= 2


@pytest.mark.parametrize("fmt,expected", [
    ("md", "# Glia TUI View Export"),
    ("csv", "Timestamp,Action"),
    ("json", '"audit_trail"'),
])
def test_export_writes_the_chosen_format(home, fmt, expected):
    out = dashboard(home, "g", "e", fmt, f"out.{fmt}")
    assert f"Exported view to out.{fmt}" in out
    assert expected in (home / f"out.{fmt}").read_text()


def test_export_defaults_and_rejects_bad_formats(home):
    assert "Invalid format" in dashboard(home, "E", "xml")
    dashboard(home, "E", "", "")
    assert len(list(home.glob("glia_export_*.md"))) == 1


def test_typing_a_command_runs_it_after_confirmation(home):
    out = dashboard(home, "about", "n", "y", "")
    assert "Are you sure you want to execute about?" in out
    assert "Glia Systems Architect" in out
    assert "Direct Execution: about" in out


def test_typing_a_command_as_a_dry_run_does_not_run_it(home):
    out = dashboard(home, "workspace-mesh", "y", "")
    assert "[DRY-RUN] Command workspace-mesh would be executed" in out
    assert not (home / "graph.csv").exists()


def test_declining_a_typed_command_does_not_run_it(home):
    dashboard(home, "workspace-mesh", "n", "n", "")
    assert not (home / "graph.csv").exists()


def test_failing_and_scan_commands_report_their_outcome(home):
    out = dashboard(home, "waste-scan", "n", "y", "", "harvest", "n", "y", "")
    assert "CPU: +" not in out and "MEM: +" not in out
    assert re.search(r"\[ERROR\s*\].*Direct Execution: harvest", out)


def test_typing_status_does_not_nest_the_dashboard(home):
    assert "Execute as dry-run?" not in dashboard(home, "status")


def test_palette_lists_matches_and_runs_the_selection(home):
    out = dashboard(home, ":", "/^wor/", "2", "n", "y", "", "3")
    assert "Palette Search: /^wor/" in out
    assert "[1] workflow" in out and "[2] workspace-mesh" in out
    assert (home / "graph.csv").exists()
    assert "Executed workspace-mesh" in out


def test_palette_dry_run_and_fuzzy_search(home):
    out = dashboard(home, ":", "wrkmsh", "1", "y", "")
    assert "[DRY-RUN] Command workspace-mesh would be executed" in out
    assert not (home / "graph.csv").exists()


def test_palette_declines_without_fake_estimates(home):
    out = dashboard(home, ":", "wastescan", "1", "n", "n", "", ":", "harvest", "1", "n", "n", "")
    assert "Are you sure you want to execute waste-scan?" in out
    assert "CPU: +" not in out and "MEM: +" not in out


def test_palette_failing_command_is_reported(home):
    assert re.search(r"\[ERROR\s*\].*Executed harvest", dashboard(home, ":", "harvest", "1", "n", "y", "", "3"))


@pytest.mark.parametrize("selection", ["", "99", "0"])
def test_palette_can_be_cancelled(home, selection):
    assert "Execute as dry-run?" not in dashboard(home, ":", "about", selection)


def test_palette_rejects_invalid_input(home):
    assert "Palette execution failed" in dashboard(home, ":", "about", "not-a-number")
    assert "No such" not in dashboard(home, ":", "/[unclosed/", "")


def test_palette_will_not_run_the_dashboard_from_itself(home):
    assert "Execute as dry-run?" not in dashboard(home, ":", "/^status$/", "1")


def test_vim_mode_navigates_and_leaves(home):
    out = dashboard(home, "v", "j", "k", "2", "4", "5", "1", "3", "i")
    assert "Vim mode activated" in out
    assert "Session Audit Trail" in out


@pytest.mark.parametrize("leave", ["q", "ESC"])
def test_vim_mode_can_be_left_with(home, leave):
    assert "Vim mode activated" in dashboard(home, "V", leave)


def test_vim_mode_colon_opens_the_palette(home):
    out = dashboard(home, "v", ":", "about", "", "i")
    assert "Palette Search: about" in out
    assert out.rindex("(Vim)") > out.index("Palette Search: about")   # and returns to vim mode


def test_tutorial_advances_through_its_steps(home):
    out = dashboard(home, "2", ":", "", "", "T", "u", "v", "i", "h", "")
    for step in range(1, 8):
        assert f"Step {step}/7" in out, step
    assert "Tutorial Complete!" in out


def violations(home, count):
    (home / "src").mkdir(exist_ok=True)
    (home / "src" / "bad.cpp").write_text("// TODO\n" * count)


def test_health_is_the_real_score(home):
    assert "System Health: 100%" in dashboard(home)
    violations(home, 2)
    assert "System Health: 80%" in dashboard(home)
    violations(home, 11)
    assert "System Health: 0%" in dashboard(home)


def test_health_matches_glia_score(home):
    violations(home, 3)
    assert "HEALTH_INDEX = 0.7" in glia(home, "score").stdout
    assert "System Health: 70%" in dashboard(home)


def test_health_without_the_score_command_is_not_invented(home):
    rules = home / ".glia" / "rules.xml"
    rules.write_text(re.sub(r'<command name="score".*?</command>', "", rules.read_text(), flags=re.S))
    assert "System Health: n/a" in dashboard(home)


def test_low_health_raises_an_alert_and_shows_in_the_sparkline(home):
    violations(home, 2)
    out = dashboard(home, "!")
    assert "HEALTH" in out and "CRITICAL" in out
    assert "\u2586" in dashboard(home, "A").split("Health Sparkline:")[-1].split("\n")[0]
    violations(home, 6)
    assert "\u2583" in dashboard(home, "A").split("Health Sparkline:")[-1].split("\n")[0]


def test_health_updates_after_a_command_changes_the_repository(home):
    violations(home, 2)
    in_repo(home)
    git(home, "rm", "-q", "--cached", "src/bad.cpp")
    # prune-current: not a dry run, confirmed, delete the one untracked file, return
    out = dashboard(home, "prune-current", "n", "y", "y", "")
    assert out.index("System Health: 80%") < out.rindex("System Health: 100%")


def test_invalid_palette_pattern_is_reported(home):
    assert "Invalid search pattern: /[unclosed/" in dashboard(home, ":", "/[unclosed/", "", "3")
    assert "Invalid search pattern" not in dashboard(home, ":", "/^about$/", "", "3")


# -------------------------------------------------------------- end of input ---
@pytest.mark.parametrize("stdin", ["", "2\n", "l\n", "l\nwrong\n", "v\n", ":\n", ":\nabout\n", "h\n", "e\n", "t\n",
                                   "about\n", "about\nn\n", "n\n"])
def test_end_of_input_ends_the_session(home, stdin):
    r = glia(home, "status", stdin=stdin, timeout=10)
    assert r.returncode == 0, r.stdout[-500:]
    assert len(r.stdout) < 200_000      # it stopped rather than redrawing


def test_plain_glia_with_no_input_exits(home):
    assert glia(home, timeout=10).returncode == 0


def test_end_of_input_never_unlocks_the_session(home):
    r = glia(home, "status", stdin="l\n4321\n", timeout=10)
    assert "GLIA SESSION LOCKED" in r.stdout
    assert "Session unlocked" not in r.stdout
    assert "Invalid PIN" not in r.stdout


def test_end_of_input_saves_the_session(home):
    glia(home, "status", stdin="+\n", timeout=10)
    assert '"tui_pane_width": "85"' in (home / "state.json").read_text()


# ------------------------------------------------------- what the screen says ---
def test_capital_q_quits(home):
    r = glia(home, "status", stdin="Q\nnever-read\n", timeout=10)
    assert r.returncode == 0
    assert r.stdout.count("Action:") == 1


def test_capital_p_opens_the_palette(home):
    assert "Palette Search: about" in dashboard(home, "P", "about", "")


def test_lower_case_p_still_pastes(home):
    out = dashboard(home, "p")
    assert "Palette Search" not in out


@pytest.mark.parametrize("key,label", [
    ("5", "Explorer"), ("6", "Commands"), ("7", "Changelog"), ("8", "History"), ("9", "Diff"),
    ("S", "Settings"), ("A", "Analytics"), ("!", "Alerts"), ("*", "Benchmarks"),
])
def test_every_view_is_named_in_the_breadcrumbs_and_has_help(home, key, label):
    out = dashboard(home, key)
    assert f"> {label}\n" in out
    assert "[u/r] Undo/Redo" in out


def test_undo_returns_to_the_first_view(home):
    out = dashboard(home, "9", "u")
    assert out.count("Side-by-Side Diff Viewer") == 1
    assert out.count("Split-Pane Dashboard") == 2


@pytest.mark.parametrize("key,heading", [("S", "System Settings"), ("A", "Health & Performance"), ("!", "Threshold Alerts")])
def test_letter_views_can_be_undone(home, key, heading):
    out = dashboard(home, "9", key, "u")
    assert out.count(heading) == 1
    assert out.count("Side-by-Side Diff Viewer") == 2


def test_tab_bar_and_hints_match_the_keys(home):
    out = dashboard(home)
    assert "T: Theme" in out and "C: Container" in out
    assert "[1-9] Switch View" in out
    cheat = dashboard(home, "h", "")
    assert "1-9" in cheat and "Quit" in cheat and "u / r" in cheat


def test_unknown_input_is_reported(home):
    out = dashboard(home, "no-such-thing", "1")
    assert "Unknown command: no-such-thing" in out


def test_workspace_view_without_the_status_command(home):
    rules = home / ".glia" / "rules.xml"
    rules.write_text(re.sub(r'<command name="workspace-status".*?</command>', "", rules.read_text(), flags=re.S))
    assert "Workspace status command not registered" in dashboard(home, "2")


def test_session_history_is_persisted_once_per_measurement(home):
    dashboard(home, "g", "g", "g")
    assert (home / "state.json").read_text().count("1.0000") == 1


def test_phase3_bookmarks_history_search_and_configurable_alerts(home):
    (home / "config.yaml").write_text("alert_health_min: 0.95\nalert_failure_limit: 1\n")
    (home / "audit.ledger").write_text("2026-12-14T00:00:00Z | PRUNE | old_repo | aged\n")
    glia(home, "about")

    out = dashboard(home, "7", "B", "1", ":", "bmk:6", "4", "filter:PRUNE", "8", "filter:about")
    assert "Bookmarked current view" in out
    assert "Opened bookmark" in out
    assert "PRUNE" in out
    assert "about" in out
    assert '"tui_bookmarks": "6"' in (home / "state.json").read_text()

    restarted = dashboard(home, ":", "unbmk:6")
    assert "Removed bookmark" in restarted


def test_legacy_and_malformed_rules_report_clear_error_without_hanging(home):
    rules = home / ".glia" / "rules.xml"
    rules.write_text('<?xml version="1.0" encoding="UTF-8"?>\n<GliaRules><Command><Name>old</Name></Command></GliaRules>\n')
    r = glia(home, stdin="q\n", timeout=5)
    assert r.returncode != 0
    assert "incompatible version" in r.stderr

    rules.write_text('<glia_rules><command name="status"></command')
    r = glia(home, stdin="q\n", timeout=5)
    assert r.returncode != 0
    assert "invalid or from an incompatible version" in r.stderr


def test_invalid_state_and_config_do_not_crash_dashboard(home):
    (home / "state.json").write_text('{"tui_pane_width": "corrupt", "tui_theme": "legacy-dark"}\n')
    (home / "config.yaml").write_text("max_repos: invalid\nmax_depth: 7 # inline\n")
    out = dashboard(home, "3")
    assert "Ignoring invalid tui_pane_width" in out
    assert "Theme: default" in out


def test_score_and_dashboard_prune_ignored_dot_and_nested_repo_dirs(home):
    bad = "void f() { ass" + "ert(tr" + "ue); }\n"
    for rel in (".cache/bad.cpp", "node_modules/pkg/bad.js", "build/bad.cpp", ".git/bad.cpp",
                "workspace/sub/bad.cpp", "nested_repo/bad.cpp"):
        target = home / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(bad)
    (home / "nested_repo" / ".git").mkdir(parents=True, exist_ok=True)
    score_out = glia(home, "score", timeout=10)
    assert score_out.returncode == 0
    assert "VIOLATIONS = 0" in score_out.stdout
    assert "System Health: 100%" in dashboard(home)


def test_phase1_removes_fake_entries_and_uses_real_system_checks(home):
    out = dashboard(home, "6", "S", "v", "i", "about", "n", "n", "")
    assert "Rules" in out and "Knowledge Base" in out and "Audit Ledger" in out
    assert "[VIM]" in out
    for fake in ("TUI Interface", "Resource Impact Preview", "CPU: +", "MEM: +", "CloudSync", "EthosAudit",
                 "VulnerabilityScan", "[I] Install Plugin", "Screen Reader Semantic", "Session Progress",
                 "then [j/k]"):
        assert fake not in out


def test_phase2_settings_persist_and_pin_is_never_exposed(home):
    out = dashboard(home, "S", "set:time", "set:tz", "set:dense", "3", "4", "E", "md", "exp.md")
    assert "Time Format: RELATIVE" in out
    assert "Time Zone:   UTC" in out
    assert "Dense Mode:  ON" in out
    assert "just now" in out
    assert "UTC" in (home / "exp.md").read_text()
    assert "1234" not in out

    restarted = dashboard(home, "S")
    assert "Time Format: RELATIVE" in restarted
    assert "Time Zone:   UTC" in restarted
    assert "Dense Mode:  ON" in restarted
    assert "(not set; prompted on lock)" in restarted


def test_phase5_config_keymap_remaps_dashboard_action(home):
    (home / "config.yaml").write_text("keymap: Z=view_workspace, W=switch_theme\n")
    out = dashboard(home, "Z", "W")
    assert "Workspace Nodes Status" in out
    assert "Theme: high-contrast" in out


def test_a_task_past_its_time_frame_is_notified_and_marked(home):
    import time
    now = int(time.time()) // 60
    folder = home / ".glia" / "workflow"
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "taskbox.tasks").write_text(
        "unit\tminutes\n"
        f"task\t1\t0\t{now - 30}\t{now - 20}\t\tRun the tests\n"
        f"task\t2\t1\t{now - 30}\t{now - 20}\t\tBuild it\n"
        f"task\t3\t0\t{now}\t{now + 60}\t\tShip it\n")
    out = dashboard(home, "3", "J", "q")
    assert 'Task 1 is over its time: "Run the tests"' in out
    assert "Task 2 is over" not in out and "Task 3 is over" not in out
    assert re.search(r"Run the tests.*over (19|20|21)m", out)


def test_workflow_tasks_go_to_the_taskbox_once(home):
    out = dashboard(home, "Z", "tpl:feature", "totaskbox:dev", "totaskbox:test:1", "totaskbox:dev", "q", "J", "q")
    assert "Added 2 tasks of feature/development to the Taskbox" in out
    assert 'Added "Add tests covering the feature" of feature/test to the Taskbox' in out
    assert "Those tasks are in the Taskbox already" in out
    tasks = (home / ".glia" / "workflow" / "taskbox.tasks").read_text()
    assert tasks.count("workflow feature/development") == 2 and tasks.count("workflow feature/test") == 1
