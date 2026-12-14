"""BDD scenarios for --help, which must describe a command and never run it."""
import re

from bdd_support import REPO_ROOT, glia, home, in_repo, needs_glia
import pytest

pytestmark = needs_glia

COMMANDS = re.findall(r'<command name="([^"]+)"', (REPO_ROOT / "data" / "rules.xml").read_text())


def contents(home):
    return {str(p.relative_to(home)): p.read_bytes() for p in home.rglob("*") if p.is_file()}


@pytest.mark.parametrize("args", [["--help"], ["-h"], ["help"], ["help", "--help"]])
def test_help_covers_the_commands_and_the_dashboard(home, args):
    r = glia(home, *args)
    assert r.returncode == 0
    for name in COMMANDS:
        assert f"  {name}\t" in r.stdout, name
    for text in ("Usage:", "COMMAND --help", "Container workspace", "Revert", "Save config",
                 "glia_container.yaml", "Left/Right", "Mouse"):
        assert text in r.stdout
    assert "\x1b[2J" not in r.stdout         # it isn't the dashboard


def test_help_lists_everything_in_the_top_bar(home):
    bar = glia(home, "status", stdin="q\n").stdout
    out = glia(home, "--help").stdout
    features = re.findall(r"m (\S: [A-Z][A-Za-z ]+?) \x1b", bar)
    assert len(features) == 18
    for feature in features:
        assert feature in out, feature


@pytest.mark.parametrize("flag", ["--help", "-h"])
@pytest.mark.parametrize("name", COMMANDS)
def test_asking_for_a_commands_help_never_runs_it(home, name, flag):
    in_repo(home)
    (home / "untracked.o").write_text("x")
    before = contents(home)
    r = glia(home, name, flag)
    assert r.returncode == 0
    assert f"glia {name}" in r.stdout
    assert contents(home) == before


@pytest.mark.parametrize("args", [["prune", "--help"], ["--help", "prune"], ["help", "prune"], ["-h", "prune"]])
def test_the_command_can_come_before_or_after(home, args):
    assert "glia prune [--dry-run]" in glia(home, *args).stdout


def test_help_for_an_unknown_command_is_a_usage_error(home):
    r = glia(home, "nope", "--help")
    assert r.returncode == 1 and "Unknown command: nope" in r.stdout


def test_documented_arguments_match_the_help(home):
    """Every argument in docs/instructions.md's one-line commands is in that command's help."""
    docs = (REPO_ROOT / "docs" / "instructions.md").read_text()
    for name in ("audit", "commit-changes", "config", "discover", "genome", "harvest", "prune", "qtl", "quick-commit",
                 "remove-binaries"):
        usage = re.search(rf"^\| `glia {name} ([^`]+)`", docs, re.M)[1].replace("\\|", "|")
        assert f"glia {name} {usage}" in glia(home, name, "--help").stdout
