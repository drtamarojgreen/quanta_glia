"""BDD scenarios for the flags and scripts that take repositories from the user.

Set GLIA_BIN to the glia binary or build it into ./build. Every scenario runs in
an isolated HOME / GLIA_HOME with its own copy of rules.xml.
"""
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parents[2]


def _find_glia():
    candidates = [os.environ.get("GLIA_BIN"), REPO_ROOT / "build" / "glia", REPO_ROOT / "glia", shutil.which("glia")]
    for c in candidates:
        if c and Path(c).is_file() and os.access(c, os.X_OK):
            return str(c)
    return None


GLIA = _find_glia()
needs_glia = pytest.mark.skipif(GLIA is None, reason="glia binary not built (set GLIA_BIN)")


@pytest.fixture
def home(tmp_path):
    h = tmp_path / "home"
    (h / ".glia").mkdir(parents=True)
    shutil.copy(REPO_ROOT / "data" / "rules.xml", h / ".glia" / "rules.xml")
    return h


def env_for(home):
    return dict(os.environ, HOME=str(home), GLIA_HOME=str(home / ".glia"))


def glia(home, *args):
    return subprocess.run([GLIA, *args], stdin=subprocess.DEVNULL, capture_output=True, text=True,
                          cwd=str(home), env=env_for(home), timeout=30)


def script(home, name, *args):
    command = ["bash"] if name.endswith(".sh") else ["python3"]
    return subprocess.run([*command, str(REPO_ROOT / "scripts" / name), *args], stdin=subprocess.DEVNULL,
                          capture_output=True, text=True, cwd=str(home), env=env_for(home), timeout=60)


def aged_entry(home, name="stale"):
    entry = home / "knowledge_base" / name
    entry.mkdir(parents=True)
    two_years_ago = time.time() - 2 * 365 * 86400
    os.utime(entry, (two_years_ago, two_years_ago))
    return entry


# ------------------------------------------------------------- glia prune ---
@needs_glia
@pytest.mark.parametrize("flags", [["--dry-run"], ["--", "--dry-run"]])
def test_prune_dry_run_changes_nothing(home, flags):
    # GIVEN an entry old enough to be archived
    entry = aged_entry(home)
    # WHEN it is pruned with --dry-run
    r = glia(home, "prune", *flags)
    # THEN the decision is reported and nothing changes
    assert r.returncode == 0, r.stdout
    assert "[DRY RUN] Archiving" in r.stdout
    assert entry.is_dir()
    assert not (home / "repo_archive").exists()
    assert not (home / "audit.ledger").exists()


@needs_glia
def test_prune_without_dry_run_archives(home):
    entry = aged_entry(home)
    assert glia(home, "prune").returncode == 0
    assert not entry.exists()
    assert (home / "repo_archive" / "stale").is_dir()
    assert "ARCHIVE" in (home / "audit.ledger").read_text()


# --------------------------------------------------------------- glia qtl ---
@needs_glia
@pytest.mark.parametrize("flags", [["--filename", "tasks.txt"], ["--filename=tasks.txt"], ["--", "--filename=tasks.txt"]])
def test_qtl_filename_saves_the_task_list(home, flags):
    r = glia(home, "qtl", *flags)
    assert r.returncode == 0, r.stdout
    assert "Task list saved to tasks.txt" in r.stdout
    assert (home / "tasks.txt").is_file()


@needs_glia
def test_qtl_filename_without_a_value_is_an_error(home):
    assert glia(home, "qtl", "--filename").returncode == 1


# ---------------------------------------------------------------- scripts ---
def test_pruner_script_starts():
    r = subprocess.run(["python3", str(REPO_ROOT / "scripts" / "pruner.py"), "--help"],
                       capture_output=True, text=True, timeout=30)
    assert r.returncode == 0, r.stderr
    assert "--dry-run" in r.stdout


def test_quanta_glia_requires_a_repository(home):
    r = script(home, "quanta_glia.py")
    assert r.returncode == 1
    assert "Usage:" in r.stderr
    assert not (home / "knowledge_base").exists()


def test_tissdb_flag_fails_rather_than_pretending_to_store(home, tmp_path):
    src = tmp_path / "repo"
    src.mkdir()
    (src / "README.md").write_text("readme\n")
    shutil.copy(REPO_ROOT / "config.yaml", home / "config.yaml")
    r = script(home, "quanta_glia.py", "--use-tissdb", str(src))
    assert r.returncode == 1
    assert "not implemented" in r.stderr
    assert not (home / "knowledge_base" / "repo").exists()


def test_disabled_llm_gives_no_answer_rather_than_a_fake_one():
    code = ("from scripts.app.research_utils import LLMClient;"
            "c = LLMClient('http://unused', False);"
            "print(c.get_completion('p'), c.get_answer('t'))")
    r = subprocess.run(["python3", "-c", code], cwd=str(REPO_ROOT), capture_output=True, text=True, timeout=30,
                       env=dict(os.environ, PYTHONDONTWRITEBYTECODE="1"))
    assert r.returncode == 0, r.stderr
    assert r.stdout.strip() == "None None"


def make_repo(path, test_script=None):
    path.mkdir(parents=True)
    subprocess.run(["git", "init", "-q", str(path)], check=True)
    if test_script is not None:
        (path / "test.sh").write_text(f"#!/bin/sh\n{test_script}\n")
        (path / "test.sh").chmod(0o755)


def test_workspace_tests_run_for_each_repository_found(home):
    make_repo(home / "workspace" / "alpha", "touch ran")
    make_repo(home / "workspace" / "beta", "touch ran")
    (home / "workspace" / "not_a_repo").mkdir()
    r = script(home, "test_workspace.sh")
    assert r.returncode == 0, r.stdout
    assert (home / "workspace" / "alpha" / "ran").exists()
    assert (home / "workspace" / "beta" / "ran").exists()
    assert "not_a_repo" not in r.stdout
    assert "Total repositories checked: 2" in r.stdout


def test_workspace_tests_report_a_failing_repository(home):
    make_repo(home / "workspace" / "good", "exit 0")
    make_repo(home / "workspace" / "bad", "exit 1")
    r = script(home, "test_workspace.sh")
    assert r.returncode == 1
    assert "Failed repositories (1)" in r.stdout


def test_workspace_tests_with_no_repositories(home):
    r = script(home, "test_workspace.sh")
    assert r.returncode == 0
    assert "No repositories" in r.stdout


@pytest.mark.parametrize("path", ["Dockerfile", "scripts/test_workspace.sh", "scripts/bootstrap.sh"])
def test_no_hardcoded_repositories(path):
    assert not re.search(r"quanta_(?!glia\b)[a-z]+|prismquanta", (REPO_ROOT / path).read_text())
