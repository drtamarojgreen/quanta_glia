"""Shared helpers for the BDD scenarios that drive the compiled glia binary.

Set GLIA_BIN to the binary or build it into ./build or ./glia. Every scenario runs
in its own HOME / GLIA_HOME with its own copy of rules.xml, and any git remote
it uses is a local bare repository, so nothing outside the temporary directory is
touched.
"""
import os
try:
    import resource
except ImportError:
    resource = None
import shutil
import subprocess
import tempfile
import time
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parents[2]


def _find_glia():
    candidates = [
        os.environ.get("GLIA_BIN"),
        REPO_ROOT / "build" / "glia",
        REPO_ROOT / "build" / "glia.exe",
        REPO_ROOT / "glia",
        REPO_ROOT / "glia.exe",
        shutil.which("glia"),
    ]
    for c in candidates:
        if c and Path(c).is_file() and os.access(c, os.X_OK):
            return str(c)
    return None


GLIA = _find_glia()
needs_glia = pytest.mark.skipif(GLIA is None, reason="glia binary not built (set GLIA_BIN)")

IDENTITY = {"GIT_AUTHOR_NAME": "t", "GIT_AUTHOR_EMAIL": "t@t", "GIT_COMMITTER_NAME": "t",
            "GIT_COMMITTER_EMAIL": "t@t", "GIT_TERMINAL_PROMPT": "0"}


@pytest.fixture
def home(tmp_path):
    """An isolated working directory with its own rules.xml and no parent repository."""
    h = tmp_path / "home"
    (h / "data").mkdir(parents=True)
    (h / ".glia").mkdir()
    shutil.copy(REPO_ROOT / "data" / "rules.xml", h / ".glia" / "rules.xml")
    return h


def env_for(home, **extra):
    return dict(os.environ, HOME=str(home), GLIA_HOME=str(home / ".glia"), COLUMNS="100", **IDENTITY, **extra)


def _limit_output():
    # A runaway loop must fail the scenario here rather than fill the disk.
    resource.setrlimit(resource.RLIMIT_FSIZE, (20_000_000, 20_000_000))


def glia(home, *args, stdin="", cwd=None, env=None, timeout=30):
    """Runs glia with stdout and stderr captured through a size-limited file."""
    with tempfile.TemporaryFile() as out, tempfile.TemporaryFile() as err:
        limit_fn = _limit_output if resource is not None else None
        p = subprocess.run([GLIA, *args], input=stdin.encode(), stdout=out, stderr=err, cwd=str(cwd or home),
                           env=env or env_for(home), timeout=timeout, preexec_fn=limit_fn)
        out.seek(0)
        err.seek(0)
        return subprocess.CompletedProcess(p.args, p.returncode, out.read().decode(errors="replace"),
                                           err.read().decode(errors="replace"))


def git(cwd, *args):
    return subprocess.run(["git", *args], cwd=str(cwd), check=True, capture_output=True, text=True,
                          env=dict(os.environ, **IDENTITY)).stdout.strip()


def commit(repo, name="f.txt", text="content\n", message="change"):
    (Path(repo) / name).parent.mkdir(parents=True, exist_ok=True)
    (Path(repo) / name).write_text(text)
    git(repo, "add", name)
    git(repo, "commit", "-qm", message)
    return git(repo, "rev-parse", "HEAD")


def make_clone(root, name):
    """A clone with a commit, tracking a local bare remote. Returns (clone, remote)."""
    remote = Path(root) / "remotes" / f"{name}.git"
    remote.mkdir(parents=True)
    git(remote, "init", "-q", "--bare", "-b", "main")
    clone = Path(root) / name
    clone.parent.mkdir(parents=True, exist_ok=True)
    git(clone.parent, "clone", "-q", str(remote), name)
    git(clone, "checkout", "-q", "-b", "main")
    commit(clone, message="initial")
    git(clone, "push", "-q", "-u", "origin", "main")
    return clone, remote


def in_repo(home):
    """Makes home a git repository with its rules committed and glia's own files ignored."""
    git(home, "init", "-q", "-b", "main")
    (home / ".gitignore").write_text("state.json\n.glia/\n")
    git(home, "add", ".")
    git(home, "commit", "-qm", "initial")
    return home


def age(path, years=2):
    then = time.time() - years * 365 * 86400
    os.utime(path, (then, then))
    return path
