"""BDD scenarios for data/bypass.xml, a repository's justified exceptions to the SDD rules."""
import os
import subprocess
from pathlib import Path

from bdd_support import REPO_ROOT, env_for, glia, home, needs_glia
import pytest

pytestmark = needs_glia

BAD = "assert(true);\n"
RULE = "Meaningless Assertion"


def source(home, name="bad.cpp", text=BAD):
    path = home / "src" / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)


def bypass(home, *entries):
    (home / "data" / "bypass.xml").write_text("<bypasses>" + "".join(entries) + "</bypasses>")


def entry(rule=RULE, file="src/bad.cpp", contains=None, reason="A justified exception."):
    attributes = f'rule="{rule}" file="{file}"' + (f' contains="{contains}"' if contains else "")
    return f"<bypass {attributes}><reason>{reason}</reason></bypass>"


def score(home):
    r = glia(home, "score")
    assert r.returncode == 0, r.stdout
    values = dict(line.split(" = ", 1) for line in r.stdout.splitlines() if " = " in line)
    values["stderr"] = r.stderr
    return values


def test_without_a_file_every_violation_counts(home):
    source(home)
    values = score(home)
    assert values["VIOLATIONS"] == "2"          # in both rule lists
    assert values["bypassed_violations"] == "0"


def test_entry_removes_the_instance_from_the_score(home):
    source(home)
    bypass(home, entry())
    values = score(home)
    assert values["VIOLATIONS"] == "0"
    assert values["bypassed_violations"] == "2"
    assert values["HEALTH_INDEX"] == "1"
    assert values["bypass_unused_entries"] == "0"


@pytest.mark.parametrize("args", [
    {"rule": "Empty Catch Block"},          # another rule
    {"file": "src/other.cpp"},              # another file
    {"contains": "no such text"},           # other code
])
def test_entry_must_match_rule_file_and_text(home, args):
    source(home)
    bypass(home, entry(**args))
    values = score(home)
    assert values["VIOLATIONS"] == "2"
    assert values["bypass_unused_entries"] == "1"


def test_contains_leaves_other_instances_counted(home):
    source(home, text="assert(true); // known\nassert(true); // new\n")
    bypass(home, entry(contains="known"))
    assert score(home)["VIOLATIONS"] == "2"     # the other line, in both lists


def test_overlapping_entries_count_the_hit_once_and_are_both_used(home):
    source(home, text="assert(true); // long comment\n")
    bypass(home, entry(contains="assert(true);"), entry(contains="assert(true); // long comment"))
    values = score(home)
    assert values["VIOLATIONS"] == "0"
    assert values["bypassed_violations"] == "2"     # one line, in two rule lists
    assert values["bypass_unused_entries"] == "0"


def test_waste_rules_are_named_by_their_full_pattern(home):
    source(home, text="// TODO later\n")
    bypass(home, entry(rule="TODO", contains="later"))
    assert score(home)["VIOLATIONS"] == "1"     # part of a pattern isn't a rule
    bypass(home, entry(rule="TODO|FIXME", contains="later"))
    assert score(home)["VIOLATIONS"] == "0"


def test_entities_in_contains_are_decoded(home):
    source(home, text='// TODO a &lt; "b"\n'.replace("&lt;", "<"))
    bypass(home, entry(rule="TODO|FIXME", contains="a &lt; &quot;b&quot;"))
    assert score(home)["VIOLATIONS"] == "0"


@pytest.mark.parametrize("bad", [
    f'<bypass rule="{RULE}" file="src/bad.cpp"></bypass>',
    f'<bypass rule="{RULE}" file="src/bad.cpp"><reason>   </reason></bypass>',
    f'<bypass rule="{RULE}"><reason>A whole rule.</reason></bypass>',
    '<bypass file="src/bad.cpp"><reason>No rule.</reason></bypass>',
    f'<bypass rule="{RULE}" file="/etc/bad.cpp"><reason>Outside.</reason></bypass>',
    f'<bypass rule="{RULE}" file="../bad.cpp"><reason>Outside.</reason></bypass>',
    f'<bypass rule="{RULE}" card="qtl" file="src/bad.cpp"><reason>Both.</reason></bypass>',
    '<bypass card="qtl" file="src/bad.cpp"><reason>Card with a file.</reason></bypass>',
])
def test_invalid_entry_has_no_effect_and_is_reported(home, bad):
    source(home)
    bypass(home, bad)
    values = score(home)
    assert values["VIOLATIONS"] == "2"
    assert "Ignoring invalid bypass" in values["stderr"]


def test_file_with_another_root_is_reported(home):
    source(home)
    (home / "data" / "bypass.xml").write_text("<other/>")
    values = score(home)
    assert values["VIOLATIONS"] == "2"
    assert "Not a <bypasses> file" in values["stderr"]


def test_bypass_comes_from_the_repository_not_glia_home(home):
    source(home)
    (home / ".glia" / "bypass.xml").write_text("<bypasses>" + entry() + "</bypasses>")
    assert score(home)["VIOLATIONS"] == "2"


def test_bypass_is_found_from_a_subdirectory(home):
    source(home)
    bypass(home, entry())
    (home / ".git").mkdir()
    r = glia(home, "score", cwd=home / "src")
    assert "VIOLATIONS = 0" in r.stdout


def test_restrictions_honours_bypass(home):
    source(home)
    bypass(home, entry())
    r = glia(home, "restrictions")
    assert r.returncode == 0
    assert "total_restrictions_violations = 0" in r.stdout
    assert "bypassed_violations = 1" in r.stdout


def test_verify_structure_honours_bypass(home):
    source(home)
    assert "Meaningless" in glia(home, "verify-structure").stdout
    bypass(home, entry())
    r = glia(home, "verify-structure")
    assert "No anomalies detected" in r.stdout
    assert "bypassed_violations = 1" in r.stdout


def test_waste_scan_honours_bypass(home):
    source(home, text="// TODO keep\n// TODO other\n")
    bypass(home, entry(rule="TODO|FIXME", contains="keep"))
    r = glia(home, "waste-scan")
    assert "TODO other" in r.stdout and "TODO keep" not in r.stdout
    assert "bypassed_violations = 1" in r.stdout


def test_this_repository_justifies_every_entry():
    import xml.etree.ElementTree as ET
    entries = ET.parse(REPO_ROOT / "data" / "bypass.xml").getroot().findall("bypass")
    assert entries
    for e in entries:
        assert (e.findtext("reason") or "").strip(), e.attrib
        assert e.get("rule") and e.get("file"), e.attrib
        assert (REPO_ROOT / e.get("file")).is_file(), e.attrib


def test_rules_have_no_repository_specific_exceptions():
    assert "<bypass" not in (REPO_ROOT / "data" / "rules.xml").read_text()


# ---------------------------------------------------------------- sorrel_test ---
def _find_sdd():
    for c in (os.environ.get("SDD_BIN"), REPO_ROOT / "build" / "sorrel_test", REPO_ROOT / "sorrel_test"):
        if c and Path(c).is_file() and os.access(c, os.X_OK):
            return str(c)
    return None


SDD = _find_sdd()
needs_sdd = pytest.mark.skipif(SDD is None, reason="sorrel_test not built (set SDD_BIN)")


def sdd(home, *args):
    return subprocess.run([SDD, *args], stdin=subprocess.DEVNULL, capture_output=True, text=True, cwd=str(home),
                          env=env_for(home), timeout=60)


@needs_sdd
def test_sdd_reviews_the_bypass_before_any_card(home):
    bypass(home, entry())
    r = sdd(home, "config_serialization")
    assert r.returncode == 0
    assert r.stdout.index("--- Bypass Review ---") < r.stdout.index("config_xml_max_repos")
    assert "bypass_entries = 1" in r.stdout
    assert "bypass_invalid_entries = 0" in r.stdout


@needs_sdd
def test_sdd_refuses_to_run_with_an_invalid_entry(home):
    bypass(home, f'<bypass rule="{RULE}" file="src/bad.cpp"></bypass>')
    r = sdd(home, "config_serialization")
    assert r.returncode == 2
    assert "Missing <reason>" in r.stderr
    assert "config_xml_max_repos" not in r.stdout


@needs_sdd
def test_sdd_skips_a_bypassed_card_and_says_why(home):
    bypass(home, '<bypass card="config_serialization"><reason>Not relevant here.</reason></bypass>')
    r = sdd(home, "config_serialization")
    assert r.returncode == 0
    assert "BYPASSED_CARD [config_serialization]: Not relevant here." in r.stdout
    assert "config_xml_max_repos" not in r.stdout


@needs_sdd
def test_sdd_without_a_bypass_file_runs_normally(home):
    r = sdd(home, "config_serialization")
    assert r.returncode == 0
    assert "bypass_entries = 0" in r.stdout
    assert "config_xml_max_repos = 50" in r.stdout


@needs_sdd
def test_sdd_unknown_card_is_still_an_error(home):
    assert sdd(home, "no-such-card").returncode == 1
