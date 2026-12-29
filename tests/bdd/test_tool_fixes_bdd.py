"""BDD scenarios for the bugs fixed in visionlint, sorrel, the SORREL card runner and the SDD suite."""
import csv
import os
import shutil
import subprocess
from pathlib import Path

from bdd_support import GLIA, REPO_ROOT, env_for, git, home, needs_glia
from test_bypass_bdd import SDD, needs_sdd
import pytest

pytestmark = needs_glia


def tool(name):
    path = Path(GLIA).with_name(name + Path(GLIA).suffix)
    if not path.is_file():
        pytest.skip(f"{name} isn't built")
    return str(path)


def run(home, program, *args, stdin="", cwd=None, **extra):
    return subprocess.run([program, *args], input=stdin, capture_output=True, text=True, errors="replace",
                          cwd=str(cwd or home), env=env_for(home, **extra), timeout=120)


def report(home, log):
    r = run(home, tool("visionlint"), "--report", "-", stdin=log)
    assert r.returncode == 0
    rows = [row.split("\t") for row in r.stdout.splitlines()]
    return [row[1:] for row in rows if row[0] == "finding"]


# ------------------------------------------------------------------- visionlint ---
@pytest.mark.parametrize("line", [
    "g++ -c src/vision/error_object.cpp -o error_object.o", "g++ -Werror -c a.cpp", "0 errors, 0 warnings",
    "no errors found", "    0 Warning(s)", "Errors: 0", "error_count = 0", "cp src/errors.cpp build/", "int errorCode = read();",
])
def test_what_only_mentions_the_word_is_not_a_finding(home, line):
    assert report(home, line + "\n") == []


@pytest.mark.parametrize("line,kind", [
    ("a.c:3:1: error: broken", "ERROR"), ("x.py:3: TypeError: no", "TYPE"), ("collect2: error: ld returned 1", "ERROR"),
    ("make: *** [Makefile:3: all] Error 2", "ERROR"), ("error[E0382]: moved", "ERROR"), ("Program.cs(12,5): error CS1002: ;", "ERROR"),
    ("cc1plus: all warnings being treated as errors", "ERROR"), ("3 errors", "ERROR"), ("types.cpp:4: error: broken", "ERROR"),
    ("a.c:3: warning: unused", "WARNING"), ("##[error]failed", "ERROR"),
])
def test_what_reports_one_is_a_finding(home, line, kind):
    assert [found[0] for found in report(home, line + "\n")] == [kind]


@pytest.mark.parametrize("line,file,number", [
    ("\x1b[1ma.c:3:1:\x1b[0m \x1b[31merror:\x1b[0m broken", "a.c", "3"), ("C:\\work\\a.c(12): error C2065", "C:\\work\\a.c", "12"),
    ("10:38:32 error: late", "", "0"), ("no luck, error", "", "0"), ("Program.cs(12,5): error CS1002", "Program.cs", "12"),
])
def test_where_a_finding_is(home, line, file, number):
    assert report(home, line + "\n")[0][1:3] == [file, number]


def try_fixes(home, log, content="one\nint total = count;\nthree\n"):
    """Runs visionlint with no settings at all. Returns the copies that it changed, and its report."""
    project, work, temporary = home / "project", home / "work", home / "temporary"
    for directory in (project, work, temporary):
        directory.mkdir(exist_ok=True)
    (project / "a.c").write_bytes(content.encode())
    (project / "Makefile").write_text("all:\n\ttrue\n")
    (work / "build.log").write_text(log.replace("PROJECT", str(project)))
    r = run(home, tool("visionlint"), "build.log", str(project), cwd=work, TMPDIR=str(temporary))
    assert r.returncode == 0, r.stderr
    copies = [path.read_bytes().decode() for path in temporary.rglob("a.c")]
    results = work / "data" / "test_runs.csv"
    rows = list(csv.DictReader(results.open())) if results.exists() else []
    assert (project / "a.c").read_bytes().decode() == content
    return sorted(copy for copy in copies if copy != content), rows


def test_the_line_that_the_log_names_is_the_one_edited(home):
    copies, rows = try_fixes(home, "a.c:2:13: error: 'count' was not declared\n")
    assert "one\nint total = coun;\nthree\n" in copies                                          # renamed on line 2
    assert any(c.startswith("one\nstd::cerr") and c.endswith("\nint total = count;\nthree\n") for c in copies)  # inserted
    assert len(copies) == 2 and {row["StartLine"] for row in rows} == {"2"}


def test_line_endings_and_the_last_line_break_are_kept(home):
    copies, _ = try_fixes(home, "a.c:2: error: 'count' was not declared\n", "one\r\nint total = count;\r\nthree\r\n")
    assert "one\r\nint total = coun;\r\nthree\r\n" in copies


@pytest.mark.parametrize("log", [
    "nosuch.c:2: error: 'count' is missing", "a.c:99: error: 'count' is missing", "a.c error: 'count' is missing",
    "error: 'count' is missing", "/etc/passwd:1: error: 'root'",
])
def test_what_changed_nothing_is_not_said_to_build(home, log):
    copies, rows = try_fixes(home, log + "\n")
    assert copies == [] and rows == []


def test_a_whole_path_into_the_project_is_followed(home):
    copies, rows = try_fixes(home, "PROJECT/a.c:2: error: 'count' was not declared\n")
    assert len(copies) == 2 and len(rows) == 2


def test_a_link_to_nowhere_does_not_stop_it(home):
    (home / "project").mkdir()
    (home / "project" / "dangling").symlink_to("nowhere")
    assert len(try_fixes(home, "a.c:2: error: 'count' was not declared\n")[0]) == 2


def test_usage_needs_no_settings(home):
    r = run(home, tool("visionlint"))
    assert r.returncode == 1 and "Usage:" in r.stderr


# ----------------------------------------------------------------------- sorrel ---
def test_sorrel_says_what_it_did(home):
    assert "capabilities available" in run(home, tool("sorrel"), "capabilities").stdout


def test_sorrel_partial_success_is_not_an_error(home, tmp_path):
    local, source = tmp_path / "repo", tmp_path / "plain"
    local.mkdir()
    source.mkdir()
    git(local, "init", "-q")
    (local / "a.txt").write_text("one\n")
    git(local, "add", "a.txt")
    git(local, "commit", "-qm", "a")
    (local / "a.txt").write_text("mine\n")
    (source / "a.txt").write_text("two\n")
    r = run(home, tool("sorrel"), "update-local", str(source), str(local), "--yes")
    assert r.returncode == 5 and "Error" not in r.stderr and "Nothing to update" in r.stdout


def test_an_option_alone_does_not_open_the_dashboard(home):
    r = run(home, tool("sorrel"), "--bogus")
    assert r.returncode == 1 and "Unknown option: --bogus" in r.stderr and not r.stdout


def test_sorrel_takes_the_workflow_from_the_rules_as_glia_does(home):
    rules = home / ".glia" / "rules.xml"
    rules.write_text(rules.read_text().replace("<item>maintenance|main</item>", "<item>maintenance|main</item><item>launch|lau</item>"))
    run(home, tool("sorrel"), "workflow")
    assert "# launch" in (home / ".glia" / "workflow" / "workflow.md").read_text()


def test_a_mistyped_command_is_not_recorded_as_a_failure(home):
    assert run(home, tool("sorrel"), "nosuch").returncode == 1
    assert not (home / ".glia" / "command.history").exists()


# ------------------------------------------------------------------ card runner ---
@pytest.fixture
def runner(home):
    compiler = shutil.which("g++")
    if not compiler or os.name == "nt":
        pytest.skip("needs g++")
    sdd = REPO_ROOT / "tests" / "sdd"
    root = home / "cards runner"
    (root / "cards").mkdir(parents=True)
    (root / "facts").mkdir()
    (root / "facts" / "environment.fact").write_text("Is platform = linux\n")
    subprocess.run([compiler, "-std=c++17", f"-I{sdd}", str(sdd / "card_runner.cpp"), str(sdd / "cpp/util/string_utils.cpp"),
                    "-o", str(root / "card_runner")], check=True, capture_output=True)

    def card(name, decorators, script):
        (root / "cards" / f"{name}.cpp").write_text(decorators + "\n")
        path = root / "cards" / name
        path.write_text("#!/bin/sh\n" + script + "\n")
        path.chmod(0o755)
    return root, card


def test_the_runner_runs_every_card_file(home, runner):
    root, card = runner
    card("first", "// @Card: inner\n// @Results value == 7", "echo 'value = 7'")
    card("second", "// @Results count == 2", "echo 'count = 2'")
    card("third", "// plain", "echo 'seen = 3'")
    r = run(home, str(root / "card_runner"))
    assert r.returncode == 0 and "runner_cards_executed = 3" in r.stdout


@pytest.mark.parametrize("decorators,script", [
    ("// @Results value == 7", "echo 'value = 8'"), ("// plain", "exit 3"),
    ("// @Results value == 7\n// @Results other == 5", "echo 'other = 5'"),
])
def test_the_runner_fails_when_a_card_does(home, runner, decorators, script):
    root, card = runner
    card("card", decorators, script)
    assert run(home, str(root / "card_runner")).returncode == 1


def test_the_runner_is_found_on_the_path(home, runner):
    root, card = runner
    card("card", "// plain", "echo 'seen = 1'")
    r = subprocess.run(["sh", "-c", "card_runner"], capture_output=True, text=True, cwd=str(home),
                       env=env_for(home, PATH=f"{root}{os.pathsep}{os.environ['PATH']}"), timeout=30)
    assert r.returncode == 0


# -------------------------------------------------------------------- sdd suite ---
@needs_sdd
def test_the_cards_leave_the_directory_as_it_was(home, tmp_path):
    work = tmp_path / "checkout"
    (work / "tests" / "sdd" / "facts").mkdir(parents=True)
    shutil.copy(REPO_ROOT / "tests/sdd/facts/enhancements.fact", work / "tests/sdd/facts")
    (work / "audit.ledger").write_text("precious\n")
    before = sorted(work.rglob("*"))
    run(home, SDD, "audit", cwd=work)
    assert (work / "audit.ledger").read_text() == "precious\n"
    assert sorted(work.rglob("*")) == before


@needs_sdd
def test_the_cards_work_with_a_temporary_directory_that_has_spaces(home, tmp_path):
    work = tmp_path / "checkout"
    (work / "tests" / "sdd" / "facts").mkdir(parents=True)
    shutil.copy(REPO_ROOT / "tests/sdd/facts/enhancements.fact", work / "tests/sdd/facts")
    spaced = tmp_path / "a temporary directory"
    spaced.mkdir()
    assert "qprocess_output = empirical_success" in run(home, SDD, "qprocess", cwd=work, TMPDIR=str(spaced)).stdout
    assert list(spaced.iterdir()) == []


@needs_sdd
def test_the_cards_wait_for_no_input(home, tmp_path):
    work = tmp_path / "checkout"
    (work / "tests" / "sdd" / "facts").mkdir(parents=True)
    shutil.copy(REPO_ROOT / "tests/sdd/facts/glia_audit.fact", work / "tests/sdd/facts")
    child = subprocess.Popen([SDD, "workflow"], stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                             cwd=str(work), env=env_for(home))
    try:
        child.wait(timeout=30)                   # with its input open, and nothing typed
    finally:
        child.kill()
        child.stdin.close()


def test_logging_to_a_bare_file_name(tmp_path):
    code = "from agent_utils.logging_utils import setup_logging; import logging; setup_logging('bare.log'); logging.info('hello')"
    subprocess.run(["python3", "-B", "-c", code], check=True, cwd=str(tmp_path), capture_output=True,
                   env=dict(os.environ, PYTHONPATH=str(REPO_ROOT)))
    assert "hello" in (tmp_path / "bare.log").read_text()
