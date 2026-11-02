"""BDD scenarios for the glia workflow, taskbox, review and clean commands.

The scenarios drive the compiled ``glia`` binary. Set GLIA_BIN to its path or
build it into ./build (``cmake -S . -B build && cmake --build build --target glia``).
Every scenario runs against an isolated HOME / GLIA_HOME.
"""
import datetime
import os
import shutil
import subprocess
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parents[2]


def _find_glia():
    candidates = [os.environ.get("GLIA_BIN"), REPO_ROOT / "build" / "glia", shutil.which("glia")]
    for c in candidates:
        if c and Path(c).is_file() and os.access(c, os.X_OK):
            return str(c)
    return None


GLIA = _find_glia()
pytestmark = pytest.mark.skipif(GLIA is None, reason="glia binary not built (set GLIA_BIN)")


@pytest.fixture
def home(tmp_path):
    h = tmp_path / "home"
    h.mkdir()
    return h


def glia(home, *args, stdin=""):
    env = dict(os.environ, HOME=str(home), GLIA_HOME=str(home / ".glia"), COLUMNS="100")
    return subprocess.run([GLIA, *args], input=stdin, capture_output=True, text=True,
                          cwd=str(home), env=env, timeout=30)


def workflow_md(home):
    return (home / ".glia" / "workflow" / "workflow.md").read_text()


def section(md, name):
    lines, inside = [], False
    for line in md.splitlines():
        if line.startswith("#"):
            inside = line.lstrip("#").strip() == name
            continue
        if inside and line.strip():
            lines.append(line)
    return lines


# --------------------------------------------------------------- workflow ---
def test_workflow_status_creates_default_sdlc_workflow(home):
    # GIVEN no ~/.glia/workflow directory
    assert not (home / ".glia").exists()
    # WHEN the user checks the workflow status
    r = glia(home, "workflow")
    # THEN the directory and a C++ SDLC workflow are created
    assert r.returncode == 0, r.stderr
    md = workflow_md(home)
    for heading in ("requirements", "design", "development", "test", "maintenance"):
        assert f"# {heading}" in md
    assert "C++" in md
    assert all(l[:2] in ("* ", "- ") for l in md.splitlines() if l and not l.startswith("#"))
    assert "Progress: 0/" in r.stdout


def test_workflow_edit_replaces_second_development_line(home):
    glia(home, "workflow")
    r = glia(home, "workflow", "edit", "dev2", "Add XML parser.")
    assert r.returncode == 0
    assert section(workflow_md(home), "development")[1] == "- Add XML parser."


def test_workflow_interactive_edit_saves_on_carriage_return(home):
    glia(home, "workflow")
    r = glia(home, "workflow", "edit", stdin="\nRefined requirement\n:q\n")
    assert r.returncode == 0
    assert section(workflow_md(home), "requirements")[1] == "- Refined requirement"


def test_workflow_delete_first_requirement(home):
    glia(home, "workflow")
    before = section(workflow_md(home), "requirements")
    assert glia(home, "workflow", "delete", "req1").returncode == 0
    assert section(workflow_md(home), "requirements") == before[1:]


def test_workflow_add_design_step_with_text_and_prompt(home):
    glia(home, "workflow")
    assert glia(home, "workflow", "add", "des", "Create a UML chart.").returncode == 0
    assert section(workflow_md(home), "design")[-1] == "- Create a UML chart."
    r = glia(home, "workflow", "add", "des", stdin="Draw sequence diagrams\n")
    assert "Add design step" in r.stdout
    assert section(workflow_md(home), "design")[-1] == "- Draw sequence diagrams"


def test_workflow_update_cycles_and_sets_status(home):
    glia(home, "workflow")
    r = glia(home, "workflow", "update", stdin="*\n\n*\n:q\n")
    assert r.returncode == 0
    req = section(workflow_md(home), "requirements")
    assert req[0].startswith("* ") and req[1].startswith("- ") and req[2].startswith("* ")
    glia(home, "workflow", "update", "req1", "-")
    assert section(workflow_md(home), "requirements")[0].startswith("- ")


def test_workflow_completed_prompts_for_archive(home):
    glia(home, "workflow")
    total = sum(1 for l in workflow_md(home).splitlines() if l.startswith("- "))
    r = glia(home, "workflow", "update", stdin="*\n" * total + "y\n")
    assert "Archive this workflow?" in r.stdout
    archive = home / ".glia" / "archive" / f"{datetime.date.today():%Y-%m-%d}-1"
    assert (archive / "workflow.md").is_file()
    assert "- " not in (archive / "workflow.md").read_text()
    assert "* " not in workflow_md(home)  # fresh workflow


def test_workflow_is_configurable_beyond_sdlc(home):
    (home / ".glia").mkdir()
    (home / ".glia" / "workflow.conf").write_text(
        "stage plan pl\nstage do\nstage check chk\nstage act\ntask plan Set objectives\n")
    glia(home, "workflow")
    md = workflow_md(home)
    assert "# plan" in md and "# requirements" not in md
    glia(home, "workflow", "add", "chk", "Measure outcome")
    assert section(workflow_md(home), "check") == ["- Measure outcome"]


# ---------------------------------------------------------------- taskbox ---
@pytest.fixture
def two_files(home):
    (home / "1").mkdir()
    (home / "2").mkdir()
    (home / "1" / "out.txt").write_text("alpha\nkeyword one\nbeta\n" + "pad\n" * 15)
    (home / "2" / "out.txt").write_text("alpha\ngamma\nbeta\n")
    glia(home, "taskbox", "store", "*1", "~/1/out.txt")
    glia(home, "taskbox", "store", "*2", "~/2/out.txt")
    return home


def test_taskbox_store_writes_env_file(two_files):
    env = (two_files / ".glia" / "workflow" / "taskbox.env").read_text()
    assert '*1 "~/1/out.txt"' in env and '*2 "~/2/out.txt"' in env


def test_taskbox_compare_uses_default_wildcards(two_files):
    r = glia(two_files, "taskbox", "compare")
    assert r.returncode == 0
    assert "keyword one" in r.stdout and "gamma" in r.stdout


def test_taskbox_search_displays_both_sides_with_zero_results(two_files):
    r = glia(two_files, "taskbox", "search", "keyword")
    lines = r.stdout.splitlines()
    assert "1/out.txt" in lines[0] and "2/out.txt" in lines[0]
    assert lines[0].index(" | ") == (100 - 3) // 2
    assert lines[1].startswith("1 result") and "0 results" in lines[1]
    assert any("2: keyword one" in l for l in lines)


def test_taskbox_context_shows_ten_lines_around_match(two_files):
    r = glia(two_files, "taskbox", "context", "keyword")
    assert "1- alpha" in r.stdout
    assert "12- pad" in r.stdout
    assert "13- pad" not in r.stdout


# ----------------------------------------------------------------- review ---
def test_review_searches_terms_in_default_wildcard(two_files):
    env = two_files / ".glia" / "workflow" / "taskbox.env"
    env.write_text(env.read_text() + 'review "alpha" "keyword" "absent"\n')
    r = glia(two_files, "review")
    assert r.returncode == 0
    assert '"alpha": 1 result' in r.stdout
    assert '"keyword": 1 result' in r.stdout
    assert '"absent": 0 results' in r.stdout
    r2 = glia(two_files, "review", str(two_files / "2" / "out.txt"))
    assert '"keyword": 0 results' in r2.stdout


# ------------------------------------------------------------------ clean ---
def test_clean_archives_and_resets_workflow(two_files):
    glia(two_files, "workflow", "add", "dev", "Unique marker step")
    r = glia(two_files, "clean")
    assert r.returncode == 0
    archive = two_files / ".glia" / "archive" / f"{datetime.date.today():%Y-%m-%d}-1"
    assert "Unique marker step" in (archive / "workflow.md").read_text()
    assert (archive / "taskbox.env").is_file()
    assert not (two_files / ".glia" / "workflow" / "taskbox.env").exists()
    assert "Unique marker step" not in workflow_md(two_files)
