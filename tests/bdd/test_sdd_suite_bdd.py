"""BDD scenarios for the SDD suite itself: its measurements have to match tests/sdd/facts."""
import re
import shutil
import subprocess

from bdd_support import REPO_ROOT, env_for, git, home
from test_bypass_bdd import SDD, needs_sdd
import pytest

pytestmark = needs_sdd


def sdd(directory, home, *args, timeout=300):
    return subprocess.run([SDD, *args], stdin=subprocess.DEVNULL, capture_output=True, text=True, cwd=str(directory),
                          env=env_for(home), timeout=timeout)


def facts(home, *lines, name="glia_audit"):
    path = home / "tests" / "sdd" / "facts" / f"{name}.facts"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("\n".join(lines) + "\n")


def test_every_fact_holds_for_this_repository(home, tmp_path):
    """The whole suite, on a copy without build output or files that git ignores."""
    copy = tmp_path / "copy"
    for name in git(REPO_ROOT, "ls-files", "-co", "--exclude-standard").split("\n"):
        if re.match(r"(src|include|data|tests?|scripts|docs|agent_utils)/", name) and (REPO_ROOT / name).is_file():
            (copy / name).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy(REPO_ROOT / name, copy / name)
    git(copy, "init", "-q")
    r = sdd(copy, home)
    report = r.stdout[r.stdout.index("--- Fact Check ---"):]
    assert r.returncode == 0, report
    assert "sdd_facts_mismatched = 0" in report


def test_a_wrong_fact_fails_the_card(home):
    facts(home, "Is dynamic_cmds_loaded = 1", "Is dynamic_cmd_name = other")
    r = sdd(home, home, "dynamic_command")
    assert r.returncode == 1
    assert "FACT_MISMATCH [dynamic_command] dynamic_cmd_name: the fact is = other, measured test-cmd" in r.stdout
    assert "sdd_facts_checked = 2" in r.stdout and "sdd_facts_mismatched = 1" in r.stdout


@pytest.mark.parametrize("fact,code", [("> 0", 0), (">= 1", 0), ("< 1", 1), ("> 1", 1), ("!= 1", 1), ("= 1.0", 0), ("~ 1", 1)])
def test_comparisons(home, fact, code):
    facts(home, f"Is dynamic_cmds_loaded {fact}")
    assert sdd(home, home, "dynamic_command").returncode == code


def test_a_fact_that_nothing_measures_fails_the_suite(home):
    facts(home, "Is dynamic_cmds_loaded = 1", "Is made_up_measurement = 1", "Is missing_comparison")
    r = sdd(home, home)
    assert r.returncode == 1
    assert "FACT_NOT_MEASURED made_up_measurement" in r.stdout
    assert "FACT_NOT_MEASURED Is missing_comparison" in r.stdout
    assert "dynamic_cmds_loaded" not in r.stdout.split("--- Fact Check ---")[1]


def test_the_suite_needs_its_facts(home):
    r = sdd(home, home)
    assert r.returncode == 2 and "No facts found" in r.stderr
