"""BDD scenarios for timed sips: each is one small test of one capability of sorrel sip."""
import re
import subprocess
import time
from pathlib import Path

from bdd_support import GLIA, env_for, git, home, needs_glia
import pytest

pytestmark = needs_glia


@pytest.fixture
def sorrel(home):
    program = Path(GLIA).with_name("sorrel" + Path(GLIA).suffix)
    if not program.is_file():
        pytest.skip("sorrel isn't built")
    git(home, "init", "-q")
    ledgers = home / "tests" / "sdd"
    ledgers.mkdir(parents=True)
    (ledgers / "sorrel_checkouts.md").write_text("# Checkouts\n")
    (ledgers / "sorrel_checkins.md").write_text("# Checkins\n")

    def run(*args):
        return subprocess.run([str(program), *args], capture_output=True, text=True, cwd=str(home), env=env_for(home), timeout=10)
    run.ledger = lambda name: (ledgers / f"sorrel_{name}.md").read_text()
    return run


def test_completion_time_is_checked_out(sorrel):
    assert sorrel("sip", "start", "small_sip", "One capability").returncode == 0
    assert sorrel("sip", "done", "--artifacts", "a.cpp").returncode != 0   # nothing was tested
    assert sorrel(*"sip test".split(), "--", "true").returncode == 0
    assert sorrel("sip", "done", "--artifacts", "a.cpp").returncode == 0
    out = sorrel.ledger("checkouts")
    assert re.search(r"- Completed: \d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ\n- Duration: \d+s\n", out)
    assert "- Observation: small_sip = 1" in out and "  - Closed: " in sorrel.ledger("checkins")


def test_a_runaway_test_is_stopped_with_what_it_started(sorrel, home):
    sorrel("sip", "start", "slow_sip", "A test that runs away")
    began = time.monotonic()
    r = sorrel(*"sip test".split(), "--limit", "1s", "--", "sh", "-c", "(sleep 2; touch survived) & sleep 5")
    assert r.returncode != 0 and time.monotonic() - began < 2
    time.sleep(1.5)
    assert not (home / "survived").exists()
    assert "exit=124" in sorrel.ledger("checkins")


def test_an_erroring_sip_is_stopped_to_be_split(sorrel):
    sorrel("sip", "start", "big_sip", "Too much at once")
    for _ in range(3):
        sorrel(*"sip test".split(), "--", "false")
    assert "smaller sip" in sorrel(*"sip test".split(), "--", "true").stderr
    assert sorrel("sip", "stop", "split", "in", "two").returncode == 0
    assert "- Observation: big_sip = 0" in sorrel.ledger("checkouts")


def test_a_sip_out_of_time_runs_no_more_tests(sorrel):
    sorrel("sip", "start", "late_sip", "Out of time", "--limit", "1s")
    time.sleep(2)
    assert "out of its 1s" in sorrel(*"sip test".split(), "--", "true").stderr


def test_the_listing_has_the_completion_time(sorrel):
    sorrel("sip", "start", "listed_sip", "Shown with its time")
    sorrel(*"sip test".split(), "--", "true")
    sorrel("sip", "done", "--artifacts", "a.cpp")
    out = sorrel("sips").stdout
    assert re.search(r"listed_sip.*\n +completed \d{4}-\S+Z in \d+s", out)
    assert "sips_timed_count = 1" in out


def test_the_panel_has_the_completion_time(sorrel, home):
    sorrel("sip", "start", "panel_sip", "Shown in the panel")
    sorrel(*"sip test".split(), "--", "true")
    sorrel("sip", "done", "--artifacts", "a.cpp")
    out = subprocess.run([GLIA, "status"], input="$\nq\nq\n", capture_output=True, text=True, errors="replace",
                         cwd=str(home), env=env_for(home), timeout=10).stdout
    assert re.search(r"panel_sip +\(\d+s\)", out) and "Completed at: " in out
