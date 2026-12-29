"""BDD scenarios for the SDD suite itself: its measurements have to match tests/sdd/facts."""
import re
import shutil
import subprocess

from bdd_support import REPO_ROOT, env_for, git, home, repository_files
from test_bypass_bdd import SDD, needs_sdd
import pytest

pytestmark = needs_sdd


def sdd(directory, home, *args, timeout=300):
    return subprocess.run([SDD, *args], stdin=subprocess.DEVNULL, capture_output=True, text=True, cwd=str(directory),
                          env=env_for(home), timeout=timeout)


def facts(home, *results, name="glia_audit"):
    """A fact file of the card, with a Results line for each of results."""
    path = home / "tests" / "sdd" / "facts" / f"{name}.fact"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("Situation: A check of the SDD runner\nIs: Facts written by a BDD scenario\nNeeds: The dynamic_command part\n" +
                    "".join(f"Results {line}\n" for line in results))


def test_every_fact_holds_for_this_repository(home, tmp_path):
    """The whole suite, on a copy without build output or files that git ignores."""
    copy = tmp_path / "copy"
    for name in repository_files():
        if re.match(r"(src|include|data|tests?|scripts|docs|agent_utils)/", name) and (REPO_ROOT / name).is_file():
            (copy / name).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy(REPO_ROOT / name, copy / name)
    git(copy, "init", "-q")
    r = sdd(copy, home)
    report = r.stdout[r.stdout.index("--- Fact Check ---"):]
    assert r.returncode == 0, report
    assert "sdd_facts_mismatched = 0" in report


def test_a_wrong_fact_fails_the_card(home):
    facts(home, "dynamic_cmds_loaded = 1", "dynamic_cmd_name = other")
    r = sdd(home, home, "dynamic_command")
    assert r.returncode == 1
    assert "FACT_MISMATCH [glia_audit] dynamic_cmd_name: expected = other, measured test-cmd" in r.stdout
    assert "sdd_facts_checked = 2" in r.stdout and "sdd_facts_mismatched = 1" in r.stdout


@pytest.mark.parametrize("fact,code", [("> 0", 0), (">= 1", 0), ("< 1", 1), ("> 1", 1), ("!= 1", 1), ("= 1.0", 0), ("~ 1", 1)])
def test_comparisons(home, fact, code):
    facts(home, f"dynamic_cmds_loaded {fact}")
    assert sdd(home, home, "dynamic_command").returncode == code


def test_a_part_checks_only_what_it_measures(home):
    facts(home, "dynamic_cmds_loaded = 1", "made_up_measurement = 1")
    r = sdd(home, home, "dynamic_command")
    assert r.returncode == 0
    assert "made_up_measurement" not in r.stdout.split("--- Fact Check ---")[1]


def test_a_fact_that_nothing_measures_fails_the_suite(home):
    facts(home, "dynamic_cmds_loaded = 1", "made_up_measurement = 1", "missing_comparison")
    r = sdd(home, home)
    assert r.returncode == 1
    report = r.stdout.split("--- Fact Check ---")[1]
    assert "FACT_NOT_MEASURED [glia_audit] made_up_measurement" in report
    assert "FACT_INVALID [glia_audit] Results missing_comparison" in report
    assert "FACTS_MISSING [enhancements] tests/sdd/facts/enhancements.fact" in r.stdout
    assert "dynamic_cmds_loaded" not in report


def test_the_suite_needs_its_facts(home):
    r = sdd(home, home)
    assert r.returncode == 2 and "No facts found" in r.stderr
