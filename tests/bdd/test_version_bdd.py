"""BDD scenarios for --version."""
import re
import subprocess
from pathlib import Path

from bdd_support import GLIA, REPO_ROOT, env_for, home, needs_glia
import pytest

pytestmark = needs_glia

VERSION = re.search(r"project\(glia_app VERSION ([\d.]+)", (REPO_ROOT / "CMakeLists.txt").read_text())[1]


def answer(home, program, *args):
    """Runs it with its input open and nothing typed, as in a terminal."""
    path = Path(GLIA).with_name(program + Path(GLIA).suffix)
    if not path.is_file():
        pytest.skip(f"{program} isn't built")
    child = subprocess.Popen([str(path), *args], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                             cwd=str(home), env=env_for(home), text=True)
    try:
        child.wait(timeout=5)
        return child.returncode, child.stdout.read(), child.stderr.read()
    finally:
        child.kill()
        child.wait()
        for stream in (child.stdin, child.stdout, child.stderr):
            stream.close()


@pytest.mark.parametrize("program", ["glia", "sorrel"])
def test_the_version_is_printed_without_rules_or_writing(home, program):
    (home / ".glia" / "rules.xml").unlink()
    before = sorted(home.rglob("*"))
    assert answer(home, program, "--version") == (0, f"{program} {VERSION}\n", "")
    assert sorted(home.rglob("*")) == before


@pytest.mark.parametrize("program", ["glia", "sorrel"])
def test_another_option_alone_is_an_error_rather_than_the_dashboard(home, program):
    code, out, err = answer(home, program, "--bogus")
    assert (code, out) == (1, "") and "Unknown option: --bogus" in err


@pytest.mark.parametrize("program", ["glia", "sorrel"])
def test_help_names_the_flag(home, program):
    assert "--version" in answer(home, program, "--help")[1]


def test_the_version_is_the_same_everywhere():
    assert f"v{VERSION}\"" in (REPO_ROOT / "data" / "rules.xml").read_text()
    assert f'version="{VERSION}.0"' in (REPO_ROOT / "cmake" / "glia.manifest").read_text()
