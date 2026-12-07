"""BDD scenarios proving that outside input never reaches a shell or git's option parser.

Each attack tries to create a marker file. URLs, commit messages, file names, branch
names and directory names can all come from someone other than the person running glia.
"""
import os
import shutil
import subprocess
import sys

from bdd_support import GLIA, REPO_ROOT, commit, env_for, git, glia, home, in_repo, make_clone, needs_glia
import pytest

MARKER = "PWNED"

# Each is a valid file, directory and (except for spaces) branch name.
PAYLOADS = [
    f"a;touch {MARKER};b",
    f"$(touch {MARKER})",
    f"`touch {MARKER}`",
    f"a&&touch {MARKER}",
    f"a|touch {MARKER}",
]
QUOTE_PAYLOADS = [f"a';touch {MARKER};'b", f'a";touch {MARKER};"b']


def no_marker(*dirs):
    for d in dirs:
        assert not list(d.rglob(MARKER)), f"injected command ran in {d}"


def repo(home):
    in_repo(home)
    commit(home, "f.txt", "one\n")
    return home


# --------------------------------------------------------------------- URLs ---
@needs_glia
@pytest.mark.parametrize("url", [f"x;touch {MARKER}", f"$(touch {MARKER})", f"`touch {MARKER}`",
                                 f"x';touch {MARKER};'", f"file:///none/$(touch {MARKER})"])
def test_harvest_url_is_not_run(home, url):
    glia(home, "init")
    glia(home, "harvest", url)
    no_marker(home)


@needs_glia
def test_harvest_url_cannot_be_a_git_option(home):
    glia(home, "init")
    glia(home, "harvest", "--", f"--upload-pack=touch {MARKER}")
    no_marker(home)


@needs_glia
def test_harvest_destination_name_is_not_run(home):
    glia(home, "init")
    glia(home, "harvest", f"file:///none/$(touch {MARKER}).git")
    no_marker(home)


@pytest.mark.parametrize("script", ["quanta_glia.py", "harvester.py", "reporting.py"])
def test_python_clone_url_cannot_be_a_git_option(home, script):
    shutil.copy(REPO_ROOT / "config.yaml", home / "config.yaml")
    subprocess.run([sys.executable, str(REPO_ROOT / "scripts" / script), f"--upload-pack=touch {MARKER}"],
                   cwd=str(home), env=env_for(home), capture_output=True, timeout=60)
    no_marker(home)


# ---------------------------------------------------------- commit messages ---
@needs_glia
@pytest.mark.parametrize("command", ["commit-changes", "quick-commit"])
@pytest.mark.parametrize("message", PAYLOADS + QUOTE_PAYLOADS)
def test_commit_message_is_not_run(home, command, message):
    repo(home)
    (home / "f.txt").write_text("two\n")
    r = glia(home, command, message, stdin="y\ny\n")
    no_marker(home)
    assert r.returncode == 0, r.stdout
    assert git(home, "log", "-1", "--format=%s") == message


# --------------------------------------------------------------- file names ---
@needs_glia
@pytest.mark.parametrize("name", PAYLOADS + QUOTE_PAYLOADS)
@pytest.mark.parametrize("command", ["add", "commit-changes"])
def test_modified_file_name_is_not_run(home, name, command):
    repo(home)
    commit(home, name, "one\n", "add it")
    (home / name).write_text("two\n")
    r = glia(home, command, stdin="y\n")
    no_marker(home)
    assert r.returncode == 0
    assert git(home, "diff", "--cached", "--name-only", "-z").rstrip("\0") == name


@needs_glia
@pytest.mark.parametrize("name", PAYLOADS + QUOTE_PAYLOADS)
def test_untracked_file_name_is_not_run(home, name):
    repo(home)
    (home / name).write_text("new\n")
    r = glia(home, "add-all", stdin="y\n")
    no_marker(home)
    assert r.returncode == 0
    assert git(home, "diff", "--cached", "--name-only", "-z").rstrip("\0") == name


@needs_glia
@pytest.mark.parametrize("command", ["add", "add-all"])
@pytest.mark.parametrize("name", ["with space.txt", "--dash-option", "-p", "café.txt", 'quo"te.txt'])
def test_unusual_file_names_are_staged_exactly(home, command, name):
    repo(home)
    if command == "add":
        commit(home, f"./{name}", "one\n", "add it")
        (home / name).write_text("two\n")
    else:
        (home / name).write_text("new\n")
    assert glia(home, command, stdin="y\n").returncode == 0
    assert git(home, "diff", "--cached", "--name-only", "-z").rstrip("\0") == name


@needs_glia
def test_renamed_file_is_offered_once_by_its_new_name(home):
    repo(home)
    git(home, "mv", "f.txt", "renamed.txt")
    r = glia(home, "add-all", stdin="y\n")
    assert r.returncode == 0
    assert "Stage renamed.txt?" in r.stdout
    assert r.stdout.count("Stage ") == 1


@needs_glia
def test_deleted_file_can_be_staged(home):
    repo(home)
    (home / "f.txt").unlink()
    assert glia(home, "add-all", stdin="y\n").returncode == 0
    assert git(home, "diff", "--cached", "--name-only") == "f.txt"


# ------------------------------------------------------------- branch names ---
@needs_glia
@pytest.mark.parametrize("branch", [f"b;touch${{IFS}}{MARKER}", f"$(touch${{IFS}}{MARKER})", f"a&&touch${{IFS}}{MARKER}"])
def test_remote_branch_name_is_not_run(home, branch):
    clone, remote = make_clone(home.parent, "project")
    other = home.parent / "other"
    git(home.parent, "clone", "-q", str(remote), "other")
    git(other, "checkout", "-q", "-b", branch)
    (other / "n.txt").write_text("n\n")
    git(other, "add", ".")
    subprocess.run(["git", "commit", "-qm", "n"], cwd=str(other), check=True,
                   env=dict(env_for(home), GIT_COMMITTER_DATE="2099-01-01T00:00:00"))
    git(other, "push", "-q", "-u", "origin", branch)
    r = glia(home, "checkout-latest", cwd=clone)
    no_marker(clone, home)
    assert r.returncode == 0, r.stdout
    assert git(clone, "symbolic-ref", "--short", "HEAD") == branch


# ---------------------------------------------------------- directory names ---
@needs_glia
@pytest.mark.parametrize("name", [f"a;touch {MARKER};b", f"$(touch {MARKER})", "with space", f"a';touch {MARKER};'b"])
@pytest.mark.parametrize("command", ["workspace-status", "workspace-sync"])
def test_workspace_directory_name_is_not_run(home, name, command):
    (home / "workspace").mkdir()
    clone, _ = make_clone(home / "workspace", name)
    r = glia(home, command)
    no_marker(home)
    assert r.returncode == 0, r.stdout
    assert "Status Unavailable" not in r.stdout    # the repository was really inspected


@needs_glia
def test_workflow_repo_url_is_still_not_run(home):
    glia(home, "workflow", "--repo", f"/none/$(touch {MARKER})/repo")
    glia(home, "workflow", "--repo", "/none/x", "--commit", f"$(touch {MARKER})")
    no_marker(home)


# --------------------------------------------- knowledge base relative paths ---
def test_quanta_glia_keeps_nested_files_apart(home, tmp_path):
    src = tmp_path / "sources" / "nested"
    (src / "sub" / "deep").mkdir(parents=True)
    (src / "README.md").write_text("TOP\n")
    (src / "sub" / "README.md").write_text("MIDDLE\n")
    (src / "sub" / "deep" / "README.md").write_text("DEEP\n")
    shutil.copy(REPO_ROOT / "config.yaml", home / "config.yaml")
    subprocess.run([sys.executable, str(REPO_ROOT / "scripts" / "quanta_glia.py"), str(src)],
                   cwd=str(home), env=env_for(home), capture_output=True, check=True, timeout=60)
    kb = home / "knowledge_base" / "nested"
    assert (kb / "README.md").read_text() == "TOP\n"
    assert (kb / "sub" / "README.md").read_text() == "MIDDLE\n"
    assert (kb / "sub" / "deep" / "README.md").read_text() == "DEEP\n"
