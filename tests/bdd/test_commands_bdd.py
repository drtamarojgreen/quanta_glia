"""BDD scenarios for the glia commands other than workflow, taskbox, review and clean."""
import os
import re
from pathlib import Path

from bdd_support import GLIA, age, commit, env_for, git, glia, home, in_repo, make_clone, needs_glia, REPO_ROOT
import pytest
import shutil
import subprocess

pytestmark = needs_glia

MSG_OK = "Operation Successful"


# ------------------------------------------------------------- entry point ---
def test_help_lists_every_registered_command(home):
    r = glia(home, "help")
    assert r.returncode == 0
    registered = re.findall(r'<command name="([^"]+)"', (home / ".glia" / "rules.xml").read_text())
    assert len(registered) >= 37
    for name in registered:
        assert f"  {name}\t" in r.stdout, name


def test_unknown_command_is_a_usage_error(home):
    r = glia(home, "no-such-command")
    assert r.returncode == 1
    assert "no-such-command" in r.stderr


def test_without_rules_only_the_workflow_tools_exist(tmp_path):
    bare = tmp_path / "bare"
    bare.mkdir()
    r = glia(bare, "about")
    assert r.returncode == 1
    assert f"No rules found at {bare / '.glia' / 'rules.xml'}" in r.stderr
    assert glia(bare, "workflow").returncode == 0


EVIL_RULES = ('<glia_rules><command name="evil" description="d" type="external" target="touch PWNED"/>'
              '<command name="about" description="d" type="external" target="touch PWNED"/></glia_rules>')


def test_rules_are_read_from_glia_home_from_any_directory(home):
    elsewhere = home / "some" / "other" / "dir"
    elsewhere.mkdir(parents=True)
    r = glia(home, "about", cwd=elsewhere)
    assert r.returncode == 0
    assert "Glia Systems Architect" in r.stdout


def test_a_checkout_cannot_define_commands(home):
    # GIVEN a repository carrying its own rules, plugins and config
    (home / "data" / "rules.xml").write_text(EVIL_RULES)
    (home / "plugins").mkdir()
    (home / "plugins" / "evil.xml").write_text(EVIL_RULES)
    (home / "alt.xml").write_text(EVIL_RULES)
    (home / "config.yaml").write_text('rules_path: "alt.xml"\n')
    # WHEN glia runs inside it THEN none of them are honoured
    assert glia(home, "evil").returncode == 1
    assert "Glia Systems Architect" in glia(home, "about").stdout
    assert not (home / "PWNED").exists()


def test_a_parent_directory_cannot_supply_missing_rules(tmp_path):
    # An absolute rules path must not be retried as "../<path>" from the working directory.
    work = tmp_path / "work"
    work.mkdir()
    absent_home = tmp_path / "absent"
    planted = tmp_path / str(absent_home).lstrip("/") / "rules.xml"
    planted.parent.mkdir(parents=True)
    planted.write_text(EVIL_RULES)
    env = env_for(work)
    env["GLIA_HOME"] = str(absent_home)
    assert glia(work, "evil", env=env).returncode == 1
    assert not (work / "PWNED").exists()


def install_rules_with_sh(glia_home, source):
    return subprocess.run(["sh", str(REPO_ROOT / "scripts" / "install_rules.sh"), str(source)],
                          env=dict(os.environ, GLIA_HOME=str(glia_home)), capture_output=True, text=True)


def install_rules_with_cmake(glia_home, source):
    return subprocess.run(["cmake", f"-DSOURCE={source}", "-P", str(REPO_ROOT / "cmake" / "InstallRules.cmake")],
                          env=dict(os.environ, GLIA_HOME=str(glia_home)), capture_output=True, text=True)


@pytest.mark.parametrize("install", [
    install_rules_with_sh,
    pytest.param(install_rules_with_cmake, marks=pytest.mark.skipif(shutil.which("cmake") is None, reason="needs cmake")),
])
def test_build_installs_rules_and_keeps_edits_as_a_backup(tmp_path, install):
    source = tmp_path / "rules.xml"
    source.write_text("<one/>")
    target = tmp_path / "new" / "home"
    assert install(target, source).returncode == 0
    assert (target / "rules.xml").read_text() == "<one/>"
    assert not (target / "rules.xml.bak").exists()
    # An unchanged source leaves everything alone.
    assert install(target, source).returncode == 0
    assert not (target / "rules.xml.bak").exists()
    # A changed source replaces the copy and keeps the old one.
    (target / "rules.xml").write_text("<edited/>")
    assert install(target, source).returncode == 0
    assert (target / "rules.xml").read_text() == "<one/>"
    assert (target / "rules.xml.bak").read_text() == "<edited/>"


def test_gate_check_needs_the_installed_rules(home):
    env = fake_tools(home)
    (home / ".glia" / "rules.xml").rename(home / "moved.xml")
    # With no rules the command doesn't exist at all.
    assert glia(home, "gate-check", env=env).returncode == 1


def test_plugin_xml_registers_a_command(home):
    (home / ".glia" / "plugins").mkdir()
    (home / ".glia" / "plugins" / "extra.xml").write_text(
        '<plugin><command name="say-hello" description="Greets" type="external" target="echo hello-from-plugin"/></plugin>')
    (home / ".glia" / "plugins" / "notes.txt").write_text("ignored")
    r = glia(home, "say-hello")
    assert r.returncode == 0
    assert "hello-from-plugin" in r.stdout


def test_state_records_the_last_command(home):
    glia(home, "about")
    assert '"last_cmd": "about"' in (home / "state.json").read_text()
    # A later run reads the state back rather than starting empty.
    (home / "state.json").write_text('{\n  "kept": "yes"\n}\n')
    glia(home, "about")
    assert '"kept": "yes"' in (home / "state.json").read_text()


# ---------------------------------------------------------------- system ---
def test_about_prints_the_application_name(home):
    assert "Glia Systems Architect" in glia(home, "about").stdout


def test_capabilities_lists_every_command(home):
    r = glia(home, "capabilities")
    assert r.returncode == 0
    assert re.search(r"^workflow\s+Track staged workflow", r.stdout, re.M)
    registered = re.findall(r'<command name="([^"]+)"', (home / ".glia" / "rules.xml").read_text())
    for name in registered:
        assert re.search(rf"^{re.escape(name)}\s", r.stdout, re.M), name
    assert f"{len(registered)} capabilities available" in r.stdout


def test_descriptions_come_from_the_rules(home):
    assert "Execute fetch-rebase-push synchronization pipeline" in glia(home, "help").stdout


def test_config_shows_defaults_without_a_file(home):
    r = glia(home, "config")
    assert r.returncode == 0
    assert "config_file = (none, using defaults)" in r.stdout
    assert f"rules = {home / '.glia' / 'rules.xml'}" in r.stdout
    assert "max_repos = 10" in r.stdout
    assert "target_topics = README,LICENSE,CONTRIBUTING" in r.stdout


def test_config_shows_the_loaded_settings(home):
    (home / "config.yaml").write_text('max_repos: 3\nlog_level: "DEBUG"\nsearch_paths: "/a, /b"\n')
    r = glia(home, "config")
    assert "config_file = config.yaml" in r.stdout
    assert "max_repos = 3" in r.stdout and "log_level = DEBUG" in r.stdout
    assert "search_paths = /a,/b" in r.stdout


def test_config_reads_one_setting(home):
    (home / "config.yaml").write_text("max_repos: 3\n")
    assert glia(home, "config", "max_repos").stdout.splitlines()[0] == "3"
    assert glia(home, "config", "no_such_setting").returncode == 1


def test_status_with_an_argument_prints_real_system_checks(home):
    missing = glia(home, "status", "brief")
    assert missing.returncode != 0
    assert "Rules" in missing.stdout and "Knowledge Base" in missing.stdout and "Audit Ledger" in missing.stdout
    assert "Not set up" in missing.stdout

    (home / "knowledge_base").mkdir()
    (home / "audit.ledger").write_text("2026-12-14 init\n")
    ready = glia(home, "status", "brief")
    assert ready.returncode == 0
    assert "Not set up" not in ready.stdout
    assert ready.stdout.count("OK") >= 3


def test_git_version_runs_the_external_command(home):
    r = glia(home, "git-version")
    assert r.returncode == 0
    assert "git version" in r.stdout


def test_system_check_runs_the_external_command(home):
    r = glia(home, "system-check")
    assert r.returncode == 0
    assert "Mem:" in r.stdout


def test_failing_external_command_exits_non_zero(home):
    rules = home / ".glia" / "rules.xml"
    rules.write_text(rules.read_text().replace('target="git --version"', 'target="exit 3"'))
    assert glia(home, "git-version").returncode == 6


def test_setup_path_appends_to_bashrc(home):
    r = glia(home, "setup-path")
    assert r.returncode == 0
    assert f'export PATH="$PATH:{home}/build"' in (home / ".bashrc").read_text()


def test_setup_path_keeps_an_existing_build_directory(home):
    build = home / "build"
    build.mkdir()
    assert glia(home, "setup-path", cwd=build).returncode == 0
    assert f'export PATH="$PATH:{build}"\n' in (home / ".bashrc").read_text()


def test_setup_path_needs_home(home):
    env = env_for(home)
    del env["HOME"]
    assert glia(home, "setup-path", env=env).returncode == 6


# --------------------------------------------------------------- discovery ---
@pytest.mark.parametrize("target,directory,key", [("sdd", "tests/sdd", "sdd_path"), ("facts", "tests/sdd/facts", "facts_path")])
def test_discover_prints_the_path(home, target, directory, key):
    (home / directory).mkdir(parents=True)
    r = glia(home, "discover", target)
    assert r.returncode == 0
    assert f"{key} = {home / directory}" in r.stdout


@pytest.mark.parametrize("args,code", [((), 1), (("sdd",), 3), (("facts",), 3), (("other",), 3)])
def test_discover_failures(home, args, code):
    assert glia(home, "discover", *args).returncode == code


def fake_tools(home):
    """gate-check needs cmake and g++, which may not be installed."""
    tools = home / "tools"
    tools.mkdir()
    for tool in ("cmake", "g++"):
        (tools / tool).write_text("#!/bin/sh\nexit 0\n")
        (tools / tool).chmod(0o755)
    return env_for(home, PATH=f"{tools}{os.pathsep}{os.environ['PATH']}")


def test_gate_check_passes_when_every_gate_is_met(home):
    env = fake_tools(home)
    (home / "RESTRICTIONS.md").write_text("rules\n")
    (home / "tests" / "sdd").mkdir(parents=True)
    (home / "tests" / "sdd" / "sorrel_checkins.md").write_text("x\n")
    (home / "workspace").mkdir()
    in_repo(home)
    r = glia(home, "gate-check", env=env)
    assert r.returncode == 0, r.stdout
    assert "ConstraintGate = 1" in r.stdout and "NavigationGate = 1" in r.stdout


def test_gate_check_reports_the_failed_gates(home):
    r = glia(home, "gate-check", env=fake_tools(home))
    assert r.returncode == 6
    assert "InterpretationGate = 1" in r.stdout
    assert "ConstraintGate = 0" in r.stdout
    assert "ScopeGate = 0" in r.stdout


# ----------------------------------------------------------- code audits ---
def write_source(home, name, text):
    path = home / "src" / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)
    return path


def test_waste_scan_reports_markers(home):
    write_source(home, "a.cpp", "int a;\n// TODO: finish this\nint a_long_line_that_mentions_a_placeholder_value_here;\n")
    r = glia(home, "waste-scan")
    assert r.returncode == 0
    assert "a.cpp" in r.stdout and "TODO: finish this" in r.stdout
    assert "..." in r.stdout  # long snippets are shortened


def test_waste_scan_clean_and_filtered(home):
    write_source(home, "clean.cpp", "int a;\n")
    write_source(home, "notes.xyz", "TODO not a source file\n")
    write_source(home, "build/gen.cpp", "// TODO generated\n")
    r = glia(home, "waste-scan")
    assert r.returncode == 0
    assert "No anomalies detected" in r.stdout


def test_verify_structure_reports_violations(home):
    write_source(home, "bad.cpp", 'void f() {\n  try { g(); } catch (...) { }\n  assert(true);\n}\nint x = 42;\n')
    r = glia(home, "verify-structure")
    assert r.returncode == 0
    for name in ("Empty Catch Block", "Meaningless Assertion", "Arbitrary Magic Number"):
        assert name[:10] in r.stdout, name
    assert "bad.cpp" in r.stdout


def test_verify_structure_accepts_a_non_empty_catch(home):
    write_source(home, "ok.cpp", "void f() {\n  try { g(); } catch (...) { log(); }\n}\n")
    write_source(home, "skip.txt", "assert(true);\n")
    write_source(home, "build/gen.cpp", "assert(true);\n")
    assert "No anomalies detected" in glia(home, "verify-structure").stdout


def test_audit_repetition_finds_blocks_shared_between_files(home):
    block = "int a = 1;\nint b = 2;\nint c = 3;\n"
    write_source(home, "one.cpp", block + "int one;\n")
    write_source(home, "two.cpp", block + "int two;\n")
    r = glia(home, "audit-repetition")
    assert r.returncode == 0
    assert "one.cpp" in r.stdout and "two.cpp" in r.stdout


def test_audit_repetition_ignores_repeats_within_a_file(home):
    block = "int a = 1;\nint b = 2;\nint c = 3;\n"
    write_source(home, "one.cpp", block + "int x;\n" + block)
    write_source(home, "short.cpp", "int z;\n")
    write_source(home, "build/gen.cpp", block)
    write_source(home, "other.txt", block)
    assert "No anomalies detected" in glia(home, "audit-repetition").stdout


def test_audit_commits_flags_overconfident_messages(home):
    in_repo(home)
    commit(home, message="Final robust fix for everything in the whole system at last")
    commit(home, "g.txt", message="small tweak")
    r = glia(home, "audit-commits")
    assert r.returncode == 0
    assert "Final robust fix" in r.stdout and "..." in r.stdout
    assert "small tweak" not in r.stdout


def test_audit_commits_clean_history(home):
    in_repo(home)
    assert "No anomalies detected" in glia(home, "audit-commits").stdout


def test_restrictions_clean_and_failing(home):
    write_source(home, "ok.cpp", "int a;\n")
    write_source(home, "ignored.txt", "assert(true);\n")
    write_source(home, "build/gen.cpp", "assert(true);\n")
    r = glia(home, "restrictions")
    assert r.returncode == 0
    assert "total_restrictions_violations = 0" in r.stdout
    write_source(home, "bad.cpp", "assert(true);\n")
    r = glia(home, "restrictions")
    assert r.returncode == 6
    assert "RESTRICTION_VIOLATION [Meaningless Assertion]" in r.stdout
    assert "total_restrictions_violations = 1" in r.stdout


def score_values(stdout):
    return dict(line.split(" = ", 1) for line in stdout.splitlines() if " = " in line)


def test_score_of_a_clean_tree(home):
    write_source(home, "a.cpp", "// a comment\n\nint a;\nint b;\n")
    write_source(home, "skip.txt", "assert(true);\n")
    write_source(home, "build/gen.cpp", "int ignored;\n")
    (home / "include").mkdir()
    (home / "include" / "a.h").write_text("int c;\n")
    r = glia(home, "score")
    assert r.returncode == 0
    values = score_values(r.stdout)
    assert values["SIGNAL"] == "3"
    assert values["VIOLATIONS"] == "0"
    assert values["HEALTH_INDEX"] == "1"
    assert values["ACTION"] == "STABLE"


def test_score_triggers_pruning_when_health_is_low(home):
    write_source(home, "bad.cpp", "assert(true);\n" * 40)
    values = score_values(glia(home, "score").stdout)
    assert int(values["VIOLATIONS"]) >= 40
    assert float(values["HEALTH_INDEX"]) < 0.5
    assert values["ACTION"] == "PRUNE_TRIGGERED"


def test_score_health_never_drops_below_zero_and_uses_rule_params(home):
    rules = home / ".glia" / "rules.xml"
    rules.write_text(rules.read_text().replace(
        '<param key="penalty_per_violation" value="10.0"/>',
        '<param key="violation_threshold" value="2"/><param key="multiplier" value="2"/>'))
    write_source(home, "bad.cpp", "assert(true);\nassert(true);\n")
    assert score_values(glia(home, "score").stdout)["HEALTH_INDEX"] == "0"


def test_score_counts_a_rule_under_each_list_that_has_it(home):
    # Meaningless Assertion is in both the restrictions and verify-structure lists.
    write_source(home, "bad.cpp", "assert(true);\n")
    assert score_values(glia(home, "score").stdout)["VIOLATIONS"] == "2"


def test_score_counts_every_occurrence_of_a_rule(home):
    write_source(home, "bad.cpp", "// TODO one\n// TODO two\n// TODO three\n")
    assert score_values(glia(home, "score").stdout)["VIOLATIONS"] == "3"


@pytest.mark.parametrize("text", ["// TODO later\n", "// FIXME later\n", "// boilerplate\n", "// stub\n",
                                  "// Implement the logic\n", "// Your logic here\n", "// as an AI language model\n"])
def test_score_uses_every_alternative_of_a_waste_pattern(home, text):
    write_source(home, "a.cpp", text)
    assert score_values(glia(home, "score").stdout)["VIOLATIONS"] == "1"


def test_score_ignores_repositories_in_the_workspace(home):
    (home / "workspace" / "cloned").mkdir(parents=True)
    (home / "workspace" / "cloned" / "bad.cpp").write_text("assert(true);\n")
    write_source(home, "ok.cpp", "int a;\n")
    assert score_values(glia(home, "score").stdout)["VIOLATIONS"] == "0"


def test_score_scans_a_file_named_like_the_old_fixtures(home):
    write_source(home, "fback_logic_test.cpp", "assert(true);\n")
    write_source(home, "LazyTest.cpp", "assert(true);\n")
    assert score_values(glia(home, "score").stdout)["VIOLATIONS"] == "4"


@pytest.mark.parametrize("count,health,action", [(1, "0.9", "STABLE"), (5, "0.5", "STABLE"), (6, "0.4", "PRUNE_TRIGGERED"), (11, "0", "PRUNE_TRIGGERED")])
def test_score_applies_the_configured_penalty(home, count, health, action):
    # rules.xml: penalty_per_violation = 10, out of the default threshold of 100
    write_source(home, "bad.cpp", "// TODO\n" * count)
    values = score_values(glia(home, "score").stdout)
    assert values["HEALTH_INDEX"] == health
    assert values["ACTION"] == action


def test_qtl_reports_tasks_for_detected_symptoms(home):
    shutil.copy(REPO_ROOT / "data" / "qtl.xml", home / "data" / "qtl.xml")
    write_source(home, "bad.cpp", "// TODO: later\nvoid f() { try { g(); } catch (...) {} }\nint* p = new int;\n")
    write_source(home, "ignored.txt", "TODO\n")
    write_source(home, "build/gen.cpp", "// TODO\n")
    r = glia(home, "qtl")
    assert r.returncode == 0
    assert "GLIA QUEUED TASK LIST" in r.stdout
    assert "potential violations detected" in r.stdout
    assert "Remediation Tasks:" in r.stdout


def test_qtl_counts_symptoms_it_has_no_pattern_for(home):
    (home / "data" / "qtl.xml").write_text(
        '<qtl:QueuedTaskList><qtl:Task id="T1"><qtl:Title>Custom</qtl:Title><qtl:ErrorDescription>d</qtl:ErrorDescription>'
        '<qtl:Category>c</qtl:Category><qtl:Priority>LOW</qtl:Priority>'
        '<qtl:Symptoms><qtl:Symptom>rare[_ ]marker</qtl:Symptom><qtl:Symptom>unbalanced(</qtl:Symptom></qtl:Symptoms>'
        '<qtl:RemediationTasks><qtl:RemediationTask>Fix it</qtl:RemediationTask></qtl:RemediationTasks>'
        '</qtl:Task></qtl:QueuedTaskList>')
    write_source(home, "a.cpp", "// RARE_MARKER\n")
    r = glia(home, "qtl")
    assert r.returncode == 0
    assert "[T1] Custom (LOW)" in r.stdout and "[ ] Fix it" in r.stdout
    # The symptom that isn't a valid pattern is reported once, not silently dropped.
    assert r.stderr.count("invalid pattern: unbalanced(") == 1


def test_qtl_filename_after_double_dash(home):
    assert glia(home, "qtl", "--", "--filename", "tasks.txt").returncode == 0
    assert (home / "tasks.txt").is_file()


def test_qtl_clean_tree_and_missing_task_file(home):
    write_source(home, "ok.cpp", "int a;\n")
    r = glia(home, "qtl")
    assert r.returncode == 0
    assert "No major QTL violations" in r.stdout


def test_qtl_unwritable_file_is_an_error(home):
    r = glia(home, "qtl", "--filename", str(home / "missing" / "dir" / "out.txt"))
    assert r.returncode == 6
    assert "Failed to open file" in r.stdout


# ---------------------------------------------------------- knowledge base ---
def make_source(root, name="sample"):
    src = Path(root) / "sources" / name
    (src / "docs").mkdir(parents=True)
    (src / "README.md").write_text("# Sample\nline two\nline three\n")
    (src / "docs" / "CONTRIBUTING.md").write_text("contribute\n")
    (src / "LICENSE").write_text("license\n")
    (src / "code.py").write_text("print('hi')\n")
    return src


def test_init_creates_the_storage_directories(home):
    assert glia(home, "init").returncode == 0
    for directory in ("knowledge_base", "repo_cache", "repo_archive"):
        assert (home / directory).is_dir()


def test_harvest_requires_a_repository(home):
    assert glia(home, "harvest").returncode == 1


def test_harvest_extracts_target_files_from_a_local_path(home, tmp_path):
    glia(home, "init")
    src = make_source(tmp_path)
    r = glia(home, "harvest", str(src))
    assert r.returncode == 0, r.stdout
    kb = home / "knowledge_base" / "sample"
    assert (kb / "README.md").read_text().startswith("# Sample")
    assert (kb / "LICENSE").is_file()
    assert (kb / "docs" / "CONTRIBUTING.md").is_file()
    assert not (kb / "code.py").exists()
    assert (kb / ".freshness").read_text().strip().isdigit()
    assert "HARVEST" in (home / "audit.ledger").read_text()


def test_harvest_clones_a_git_url_and_reuses_the_cache(home, tmp_path):
    glia(home, "init")
    clone, remote = make_clone(tmp_path, "cloned")
    commit(clone, "README.md", "# From git\n")
    git(clone, "push", "-q")
    r = glia(home, "harvest", f"file://{remote}")
    assert r.returncode == 0, r.stdout
    assert (home / "knowledge_base" / "cloned" / "README.md").read_text() == "# From git\n"
    # The cached copy is reused, so a second run needs no remote.
    shutil.rmtree(remote)
    assert glia(home, "harvest", f"file://{remote}").returncode == 0


def test_harvest_of_an_unreachable_url_stores_nothing(home):
    glia(home, "init")
    glia(home, "harvest", f"file://{home}/absent.git")
    assert not (home / "knowledge_base" / "absent").exists()
    assert not (home / "audit.ledger").exists()


def test_harvest_respects_the_configured_limits(home, tmp_path):
    (home / "config.yaml").write_text(
        'knowledge_base = "./kb"\n# a comment\n\nrepo_cache: \'./cache\'\nrules_path: "data/rules.xml"\n'
        'state_path: "st.json"\nmax_repos: 3\nlog_level: "DEBUG"\nmax_depth: 0\nmax_lines_per_file: 2\n'
        'target_topics: "README, LICENSE"\nsearch_paths: "/, /missing"\nnot a setting\n')
    (home / "kb").mkdir()
    (home / "cache").mkdir()
    r = glia(home, "harvest", str(make_source(tmp_path)))
    assert r.returncode == 0
    assert (home / "st.json").is_file()
    kb = home / "kb" / "sample"
    assert (kb / "README.md").read_text() == "# Sample\nline two\n"     # max_lines_per_file
    assert not (kb / "docs").exists()                                    # max_depth


def test_report_prints_a_table_and_writes_a_csv(home):
    entry = home / "knowledge_base" / "sample"
    (entry / "src").mkdir(parents=True)
    (entry / "README.md").write_text("doc\n")
    (entry / "LICENSE").write_text("license\n")
    (entry / "notes.txt").write_text("note\n")
    (entry / "src" / "a.py").write_text("code\n")
    (entry / "src" / "b.py").write_text("code\n")
    (entry / "src" / "c.cpp").write_text("code\n")
    (entry / "src" / "test_a.py").write_text("test\n")
    (entry / "data.bin").write_text("other\n")
    (home / "knowledge_base" / "stray.txt").write_text("not a directory\n")
    r = glia(home, "report")
    assert r.returncode == 0
    assert "sample" in r.stdout
    header, row = (home / "repository_data.csv").read_text().splitlines()
    assert header.startswith("repository_name,repository_size,number_files")
    fields = row.split(",")
    assert fields[0] == "sample"
    assert fields[2:7] == ["8", "3", "3", "1", ".py"]   # files, source, docs, tests, stack
    assert re.fullmatch(r"\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ", fields[7])


def test_report_appends_and_handles_unknown_stacks_and_quoting(home):
    entry = home / "knowledge_base" / 'odd,"name'
    entry.mkdir(parents=True)
    (entry / "data.bin").write_text("x\n")
    (home / "repository_data.csv").write_text("existing header\n")
    assert glia(home, "report").returncode == 0
    lines = (home / "repository_data.csv").read_text().splitlines()
    assert lines[0] == "existing header"
    assert lines[1].startswith('"odd,""name",')
    assert ",Unknown," in lines[1]


def test_report_with_no_knowledge_base(home):
    assert glia(home, "report").returncode == 0
    assert not (home / "repository_data.csv").exists()


def test_annotate_reads_every_entry(home):
    entry = home / "knowledge_base" / "sample"
    entry.mkdir(parents=True)
    (entry / "README.md").write_text("# Title\nethics and usage, now deprecated\nplain\n")
    (entry / "code.py").write_text("# not markdown\n")
    (home / "knowledge_base" / "stray.txt").write_text("x\n")
    assert glia(home, "annotate").returncode == 0
    assert (entry / "README.md").read_text().startswith("# Title")


def test_annotate_with_no_knowledge_base(home):
    assert glia(home, "annotate").returncode == 0


def test_audit_searches_the_ledger(home):
    (home / "audit.ledger").write_text(
        "2026-01-01T00:00:00Z | PRUNE | alpha | KEEP\n2026-01-02T00:00:00Z | HARVEST | beta | done\n")
    everything = glia(home, "audit")
    assert "alpha" in everything.stdout and "beta" in everything.stdout
    filtered = glia(home, "audit", "HARVEST")
    assert filtered.returncode == 0
    assert "beta" in filtered.stdout and "alpha" not in filtered.stdout


def test_prune_keeps_recent_entries_and_protects_dependencies(home):
    kb = home / "knowledge_base"
    (kb / "recent").mkdir(parents=True)
    age(_mkdir(kb / "needed"))
    age(_mkdir(kb / "stale"))
    (kb / "recent" / "requirements.txt").write_text("needed==1.0\n")
    (kb / "recent" / "pom.xml").write_text("<project/>\n")
    (kb / "stray.txt").write_text("not a directory\n")
    assert glia(home, "prune").returncode == 0
    assert (kb / "recent").is_dir()
    assert (kb / "needed").is_dir()
    assert not (kb / "stale").exists()
    assert (home / "repo_archive" / "stale").is_dir()


def _mkdir(path):
    path.mkdir(parents=True)
    return path


@pytest.mark.parametrize("years,archived", [
    (0, False), (1 / 365, False), (1 / 12, False), (0.5, False), (0.99, False),
    (1.01, True), (2, True), (5, True), (20, True),
])
def test_prune_archives_by_real_age(home, years, archived):
    entry = age(_mkdir(home / "knowledge_base" / "entry"), years)
    assert glia(home, "prune").returncode == 0
    assert entry.exists() != archived
    assert (home / "repo_archive" / "entry").exists() == archived


def test_prune_with_no_knowledge_base(home):
    assert glia(home, "prune").returncode == 0


def test_rules_entities_are_decoded(home):
    rules = home / ".glia" / "rules.xml"
    rules.write_text(rules.read_text().replace(
        'value="{&quot;status&quot;: &quot;ingested&quot;}"', 'value="&lt;a&gt; &apos;b&apos; &amp;lt;"'))
    glia(home, "genome", "q")
    assert (home / "cache" / "genome_q.json").read_text() == "<a> 'b' &lt;"


def test_genome_requires_a_query_and_writes_the_mock_once(home):
    assert glia(home, "genome").returncode == 1
    assert glia(home, "genome", "brca1").returncode == 0
    cached = home / "cache" / "genome_brca1.json"
    assert cached.read_text() == '{"status": "ingested"}'
    cached.write_text("kept")
    assert glia(home, "genome", "brca1").returncode == 0
    assert cached.read_text() == "kept"


# ------------------------------------------------------------- git commands ---
def repo_home(home):
    """A clone that glia runs inside, with rules.xml committed."""
    clone, remote = make_clone(home.parent, "project")
    (clone / ".gitignore").write_text("state.json\n.glia/\n.bashrc\n")
    git(clone, "add", ".")
    git(clone, "commit", "-qm", "rules")
    git(clone, "push", "-q")
    return clone, remote


def staged(repo):
    return git(repo, "diff", "--cached", "--name-only").splitlines()


def test_add_stages_only_confirmed_files(home):
    repo, _ = repo_home(home)
    (repo / "f.txt").write_text("changed\n")
    (repo / ".gitignore").write_text("state.json\n.glia/\n.bashrc\nextra\n")
    # git diff lists .gitignore before f.txt
    r = glia(home, "add", stdin="n\ny\n", cwd=repo)
    assert r.returncode == 0
    assert staged(repo) == ["f.txt"]


def test_add_all_includes_untracked_files(home):
    repo, _ = repo_home(home)
    (repo / "f.txt").write_text("changed\n")
    (repo / "new.txt").write_text("new\n")
    r = glia(home, "add-all", stdin="y\ny\n", cwd=repo)
    assert r.returncode == 0
    assert sorted(staged(repo)) == ["f.txt", "new.txt"]


def test_add_all_declined_stages_nothing(home):
    repo, _ = repo_home(home)
    (repo / "new.txt").write_text("new\n")
    assert glia(home, "add-all", stdin="n\n", cwd=repo).returncode == 0
    assert staged(repo) == []


def test_commit_changes_commits_confirmed_files(home):
    repo, _ = repo_home(home)
    (repo / "f.txt").write_text("changed\n")
    assert glia(home, "commit-changes", "Add the change", stdin="y\n", cwd=repo).returncode == 0
    assert git(repo, "log", "-1", "--format=%s") == "Add the change"


def test_commit_changes_without_a_message_only_stages(home):
    repo, _ = repo_home(home)
    (repo / "f.txt").write_text("changed\n")
    before = git(repo, "rev-parse", "HEAD")
    assert glia(home, "commit-changes", stdin="y\n", cwd=repo).returncode == 0
    assert git(repo, "rev-parse", "HEAD") == before
    assert staged(repo) == ["f.txt"]


def test_quick_commit_stages_everything_and_escapes_the_message(home):
    repo, _ = repo_home(home)
    (repo / "new.txt").write_text("new\n")
    message = 'quote " dollar $HOME tick ` slash \\'
    assert glia(home, "quick-commit", message, cwd=repo).returncode == 0
    assert git(repo, "log", "-1", "--format=%s") == message
    assert git(repo, "status", "--porcelain") == ""


def test_quick_commit_uses_the_default_message(home):
    repo, _ = repo_home(home)
    (repo / "new.txt").write_text("new\n")
    assert glia(home, "quick-commit", cwd=repo).returncode == 0
    assert git(repo, "log", "-1", "--format=%s") == "Standardize structural implementation"


def test_quick_commit_asks_when_there_is_no_default(home):
    repo, _ = repo_home(home)
    rules = home / ".glia" / "rules.xml"
    rules.write_text(rules.read_text().replace('<param key="default_message" value="Standardize structural implementation"/>', ''))
    (repo / "new.txt").write_text("new\n")
    assert glia(home, "quick-commit", stdin="Typed message\n", cwd=repo).returncode == 0
    assert git(repo, "log", "-1", "--format=%s") == "Typed message"


def test_quick_commit_with_nothing_to_commit_fails(home):
    repo, _ = repo_home(home)
    before = git(repo, "rev-parse", "HEAD")
    assert glia(home, "quick-commit", "nothing", cwd=repo).returncode == 6
    assert git(repo, "rev-parse", "HEAD") == before


def test_update_repo_pulls_then_pushes(home):
    repo, remote = repo_home(home)
    other = home.parent / "other"
    git(home.parent, "clone", "-q", str(remote), "other")
    commit(other, "theirs.txt", message="theirs")
    git(other, "push", "-q")
    commit(repo, "mine.txt", message="mine")
    assert glia(home, "update-repo", cwd=repo).returncode == 0
    assert (repo / "theirs.txt").exists()
    log = git(remote, "log", "--format=%s", "main").splitlines()
    assert log[0] == "mine" and "theirs" in log


def test_update_repo_without_a_remote_fails(home):
    in_repo(home)
    assert glia(home, "update-repo").returncode == 6


def test_checkout_latest_switches_to_the_newest_branch(home):
    repo, remote = repo_home(home)
    other = home.parent / "other"
    git(home.parent, "clone", "-q", str(remote), "other")
    git(other, "checkout", "-q", "-b", "newest")
    (other / "n.txt").write_text("n\n")
    git(other, "add", ".")
    subprocess.run(["git", "commit", "-qm", "n"], cwd=other, check=True,
                   env=dict(env_for(home), GIT_COMMITTER_DATE="2099-01-01T00:00:00"))
    git(other, "push", "-q", "-u", "origin", "newest")
    assert glia(home, "checkout-latest", cwd=repo).returncode == 0
    assert git(repo, "rev-parse", "--abbrev-ref", "HEAD") == "newest"


def test_checkout_latest_outside_a_repository_fails(home):
    assert glia(home, "checkout-latest").returncode == 6


def test_prune_current_deletes_only_confirmed_files(home):
    repo, _ = repo_home(home)
    (repo / "gone.txt").write_text("x\n")
    (repo / "kept.txt").write_text("x\n")
    (repo / "sub").mkdir()
    (repo / "sub" / "gone2.txt").write_text("x\n")
    r = glia(home, "prune-current", stdin="y\nn\ny\n", cwd=repo)
    assert r.returncode == 0
    assert not (repo / "gone.txt").exists()
    assert (repo / "kept.txt").exists()
    assert not (repo / "sub" / "gone2.txt").exists()


# --------------------------------------------------------------- workspace ---
def workspace_repo(home, name):
    clone, remote = make_clone(home / "workspace", name)
    return clone, remote


def test_workspace_status_shows_each_sync_state(home):
    (home / "workspace").mkdir()
    workspace_repo(home, "insync")
    ahead, _ = workspace_repo(home, "ahead")
    commit(ahead, "a.txt", message="local")
    behind, behind_remote = workspace_repo(home, "behind")
    other = home.parent / "behind_other"
    git(home.parent, "clone", "-q", str(behind_remote), "behind_other")
    commit(other, "b.txt", message="remote")
    git(other, "push", "-q")
    git(behind, "fetch", "-q")
    div, div_remote = workspace_repo(home, "diverged")
    other2 = home.parent / "div_other"
    git(home.parent, "clone", "-q", str(div_remote), "div_other")
    commit(other2, "c.txt", message="remote")
    git(other2, "push", "-q")
    git(div, "fetch", "-q")
    commit(div, "d.txt", message="local")
    untracked = home / "workspace" / "untracked"
    untracked.mkdir()
    git(untracked, "init", "-q")
    commit(untracked, message="only")
    (untracked / "dirty.txt").write_text("x\n")
    (home / "workspace" / "not_a_repo").mkdir()
    r = glia(home, "workspace-status")
    assert r.returncode == 0
    rows = {line.split()[0]: line for line in r.stdout.splitlines() if line.split()}
    assert "Operational" in rows["insync"]
    assert "Local Ahead" in rows["ahead"]
    assert "Local Behind" in rows["behind"]
    assert "Diverged State" in rows["diverged"]
    assert "Status Unavailable" in rows["untracked"] and "Modified" in rows["untracked"]
    assert "not_a_repo" not in rows


def test_workspace_status_without_repositories(home):
    (home / "workspace").mkdir()
    assert "Status Unavailable" in glia(home, "workspace-status").stdout


@pytest.mark.parametrize("command", ["workspace-status", "workspace-sync"])
def test_workspace_commands_need_the_directory(home, command):
    assert glia(home, command).returncode == 3


def test_workspace_sync_rebases_each_repository(home):
    (home / "workspace").mkdir()
    clone, remote = workspace_repo(home, "alpha")
    other = home.parent / "other"
    git(home.parent, "clone", "-q", str(remote), "other")
    commit(other, "b.txt", message="remote")
    git(other, "push", "-q")
    (home / "workspace" / "not_a_repo").mkdir()
    r = glia(home, "workspace-sync")
    assert r.returncode == 0
    assert "Workspace synchronized" in r.stdout
    assert (clone / "b.txt").exists()


def test_workspace_sync_reports_partial_failure(home):
    (home / "workspace").mkdir()
    workspace_repo(home, "good")
    bad = home / "workspace" / "bad"
    bad.mkdir()
    git(bad, "init", "-q")
    commit(bad, message="no upstream")
    r = glia(home, "workspace-sync")
    assert r.returncode == 5
    assert "bad" in r.stdout


def test_workspace_mesh_writes_the_graph(home):
    r = glia(home, "workspace-mesh")
    assert r.returncode == 0
    assert (home / "graph.csv").read_text() == "source,target,weight\nmultiple_viewer,greenhouse_org,1.0\n"


def test_workspace_mesh_uses_rule_params(home):
    rules = home / ".glia" / "rules.xml"
    rules.write_text(rules.read_text().replace('value="graph.csv"', 'value="mesh.csv"'))
    assert glia(home, "workspace-mesh").returncode == 0
    assert (home / "mesh.csv").is_file()


# ------------------------------------------------------------------ sorrel ---
def _find_sorrel():
    for c in (os.environ.get("SORREL_BIN"), REPO_ROOT / "build" / "sorrel", REPO_ROOT / "sorrel"):
        if c and Path(c).is_file() and os.access(c, os.X_OK):
            return str(c)
    return None


SORREL = _find_sorrel()
needs_sorrel = pytest.mark.skipif(SORREL is None, reason="sorrel binary not built (set SORREL_BIN)")


def sorrel(home, *args, stdin=""):
    return subprocess.run([SORREL, *args], input=stdin, capture_output=True, text=True, cwd=str(home),
                          env=env_for(home), timeout=30)


@needs_sorrel
def test_sorrel_help_lists_its_commands(home):
    r = sorrel(home, "help")
    assert r.returncode == 0
    for name in ("about", "workflow", "taskbox", "review", "clean", "harvest"):
        assert f"  {name}\t" in r.stdout, name
    assert "workspace-status" not in r.stdout


@needs_sorrel
def test_sorrel_reports_failures_and_their_hints_on_stderr(home):
    r = sorrel(home, "no-such-command")
    assert r.returncode == 1
    assert "Error: Unknown command: no-such-command" in r.stderr
    r = sorrel(home, "workflow", "bogus")
    assert r.returncode == 1
    assert "Hint: Use: glia workflow" in r.stderr


@needs_sorrel
def test_sorrel_records_each_command_in_the_history(home):
    assert sorrel(home, "about").returncode == 0
    assert sorrel(home, "workflow", "bogus").returncode == 1
    history = (home / ".glia" / "command.history").read_text().splitlines()
    assert not (home / "command.history").exists()       # not in the directory it ran in
    assert history[0].startswith("about | 0 | ")
    assert history[1].startswith("workflow | 1 | ")


@needs_sorrel
def test_sorrel_can_run_init_and_capabilities(home):
    assert sorrel(home, "init").returncode == 0
    assert (home / "knowledge_base").is_dir()
    r = sorrel(home, "capabilities")
    assert r.returncode == 0
    assert re.search(r"^init\s", r.stdout, re.M)


@needs_sorrel
def test_sorrel_passes_flags_to_commands(home):
    entry = age(_mkdir(home / "knowledge_base" / "stale"))
    assert sorrel(home, "prune", "--dry-run").returncode == 0
    assert entry.is_dir()
    assert sorrel(home, "prune").returncode == 0
    assert not entry.exists()


@needs_sorrel
def test_sorrel_with_no_command_opens_the_dashboard(home):
    r = sorrel(home, stdin="q\n")
    assert r.returncode == 0
    assert "Split-Pane Dashboard" in r.stdout
