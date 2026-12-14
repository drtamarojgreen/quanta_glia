"""BDD scenarios for the dashboard's container workspace.

A stand-in `docker` runs each command for real, with a local directory as the container's
home directory, so git, tar, find and rm all do their work without a Docker daemon.
"""
import os
import tarfile

from bdd_support import commit, env_for, git, glia, home, make_clone, needs_glia
import pytest

pytestmark = needs_glia

DOCKER = r"""#!/usr/bin/env python3
import os, shutil, subprocess, sys
args = sys.argv[1:]
with open(os.environ["FAKE_LOG"], "a") as log:
    log.write(repr(args) + "\n")
home = os.environ["FAKE_HOME"]
def known(container):
    if container != "box1":
        sys.exit("Error response from daemon: No such container: " + container)
if args[0] == "exec":
    args, cwd = args[1:], "/"
    if args[0] == "-w":
        cwd, args = args[1], args[2:]
    known(args[0])
    sys.exit(subprocess.run(args[1:], cwd=cwd, env=dict(os.environ, HOME=home)).returncode)
assert args[:2] == ["cp", "-L"]
container, path = args[2].split(":", 1)
known(container)
shutil.copyfile(path, args[3])
"""


@pytest.fixture
def box(home, tmp_path):
    """The container's home directory, with a repository to clone and its first commit."""
    bin_dir = tmp_path / "bin"
    bin_dir.mkdir()
    (bin_dir / "docker").write_text(DOCKER)
    (bin_dir / "docker").chmod(0o755)
    inside = tmp_path / "inside"
    inside.mkdir()
    clone, remote = make_clone(tmp_path / "origin", "proj")
    first = git(clone, "rev-parse", "HEAD")
    commit(clone, name="later.txt")
    git(clone, "push", "-q")

    class Box:
        path, url, sha, log = inside, str(remote), first, tmp_path / "docker.log"
        fields = ["C", "1", "box1", "2", str(remote), "3", first]

        @staticmethod
        def run(*keys):
            env = env_for(home, FAKE_HOME=str(inside), FAKE_LOG=str(tmp_path / "docker.log"))
            env["PATH"] = f"{bin_dir}{os.pathsep}{env['PATH']}"
            # A wide pane keeps long paths on one row.
            r = glia(home, "status", stdin="".join(k + "\n" for k in ["+"] * 30 + list(keys)) + "q\nq\n", env=env)
            assert r.returncode == 0, r.stdout[-2000:]
            return r.stdout
    return Box


def names(path):
    with tarfile.open(path) as tar:
        return tar.getnames()


def test_the_page_has_both_panels_and_returns_to_the_dashboard(box):
    out = box.run("C")
    for text in ("- Container Workspace -", "- Progress -", "[1] Container ID", "[2] Repository URL",
                 "[3] Commit hash", "[S] Setup", "[A] Archive", "[C] Clean", "[4] Path", "[M] Make Patch", "[K] Copy Patch",
                 "[P] Copy"):
        assert text in out
    assert out.rindex("Split-Pane Dashboard") > out.index("- Progress -")


def test_setup_checks_out_the_commit_and_copies_the_start_archive(box, home):
    out = box.run(*box.fields, "S")
    assert git(box.path / "proj", "rev-parse", "HEAD") == box.sha
    assert (box.path / "proj_start.tar").exists()
    assert "proj/f.txt" in names(home / "proj_start.tar")
    assert "proj/later.txt" not in names(home / "proj_start.tar")
    assert "[ .. ] Clone proj" in out and "[ OK ] Clone proj" in out
    assert "Container setup finished" in out


def test_archive_holds_the_edits(box, home):
    box.run(*box.fields, "S")
    (box.path / "proj" / "edited.txt").write_text("edit")
    box.run(*box.fields, "A")
    assert "proj/edited.txt" in names(home / "proj_end.tar")
    assert "proj/edited.txt" not in names(home / "proj_start.tar")


def test_the_patch_buttons_come_before_copy(box):
    out = box.run("C")
    assert out.index("[M] Make Patch") < out.index("[K] Copy Patch") < out.index("[P] Copy") < out.index("[U] Push Changes")


def test_a_patch_has_every_change_and_applies_to_the_commit(box, home, tmp_path):
    box.run(*box.fields, "S")
    proj = box.path / "proj"
    commit(proj, "committed.txt", "committed in the container\n")
    (proj / "f.txt").write_text("edited\n")
    (proj / "fresh file.txt").write_text("untracked\n")
    (proj / "image.bin").write_bytes(bytes(range(256)))
    git(proj, "add", "f.txt")
    before = git(proj, "status", "--porcelain")
    out = box.run(*box.fields, "M", "K")
    assert "Container patch finished" in out and "Container patch copy finished" in out
    assert git(proj, "status", "--porcelain") == before            # what is staged stays as it was

    clean = tmp_path / "clean"
    git(tmp_path, "clone", "-q", box.url, "clean")
    git(clean, "checkout", "-q", box.sha)
    git(clean, "apply", str(home / "proj.patch"))
    for name in ("committed.txt", "f.txt", "fresh file.txt", "image.bin"):
        assert (clean / name).read_bytes() == (proj / name).read_bytes()


def test_a_patch_removes_deleted_files_and_leaves_out_ignored_ones(box, home):
    box.run(*box.fields, "S")
    (box.path / "proj" / "f.txt").unlink()
    (box.path / "proj" / ".gitignore").write_text("*.log\n")
    (box.path / "proj" / "build.log").write_text("noise\n")
    box.run(*box.fields, "M", "K")
    patch = (home / "proj.patch").read_text()
    assert "deleted file mode" in patch and ".gitignore" in patch and "noise" not in patch


def test_the_containers_git_settings_do_not_spoil_the_patch(box, home):
    box.run(*box.fields, "S")
    for key, value in (("color.ui", "always"), ("diff.noprefix", "true"), ("diff.external", "false")):
        git(box.path / "proj", "config", key, value)
    (box.path / "proj" / "f.txt").write_text("edited\n")
    box.run(*box.fields, "M", "K")
    patch = (home / "proj.patch").read_text()
    assert patch.startswith("diff --git a/f.txt b/f.txt") and "\x1b" not in patch


def test_patch_problems_are_explained_and_keep_the_older_patch(box, home):
    assert "There is no patch yet" in box.run(*box.fields, "K")
    box.run(*box.fields, "S")
    assert "Nothing has changed since" in box.run(*box.fields, "M")
    (box.path / "proj" / "f.txt").write_text("edited\n")
    box.run(*box.fields, "M")
    older = (box.path / "proj.patch").read_text()
    assert "[FAIL] Create proj.patch" in box.run(*box.fields, "3", "deadbeef", "M")
    assert (box.path / "proj.patch").read_text() == older
    assert sorted(p.name for p in box.path.iterdir()) == ["proj", "proj.patch", "proj_start.tar"]
    assert not (box.path / "proj" / ".git" / "glia_patch_index").exists()


def test_copying_a_patch_asks_before_overwriting(box, home):
    box.run(*box.fields, "S")
    (box.path / "proj" / "f.txt").write_text("edited\n")
    (home / "proj.patch").write_text("mine")
    assert "nothing was overwritten" in box.run(*box.fields, "M", "K", "n")
    assert (home / "proj.patch").read_text() == "mine"
    box.run(*box.fields, "K", "y")
    assert (home / "proj.patch").read_text().startswith("diff --git")


def test_clean_removes_the_patch_from_the_container(box, home):
    box.run(*box.fields, "S")
    (box.path / "proj" / "f.txt").write_text("edited\n")
    box.run(*box.fields, "M", "K", "C", "y")
    assert list(box.path.iterdir()) == [] and (home / "proj.patch").exists()


def test_clean_removes_only_its_own_files_after_confirming(box, home):
    (box.path / "keep.txt").write_text("x")
    box.run(*box.fields, "S", "A", "C", "n")
    assert (box.path / "proj").exists()
    box.run(*box.fields, "C", "y")
    assert [p.name for p in box.path.iterdir()] == ["keep.txt"]
    assert (home / "proj_start.tar").exists() and (home / "proj_end.tar").exists()


def test_clean_covers_every_repository_set_up_this_session(box, tmp_path):
    other, remote = make_clone(tmp_path / "second", "other")
    box.run(*box.fields, "S", "2", str(remote), "3", git(other, "rev-parse", "HEAD"), "S", "C", "y")
    assert list(box.path.iterdir()) == []


def test_copy_a_file(box, home):
    (box.path / "it's a file.txt").write_text("data")
    box.run(*box.fields, "4", "it's a file.txt", "P")
    assert (home / "it's a file.txt").read_text() == "data"


def test_copy_a_directory_copies_each_file_individually(box, home):
    docs = box.path / "docs"
    (docs / "sub").mkdir(parents=True)
    (docs / "a.txt").write_text("a")
    (docs / "sub" / "b c.txt").write_text("b")
    (docs / "odd\nname").write_text("n")
    (docs / "link").symlink_to("a.txt")
    (docs / "broken").symlink_to("missing")
    out = box.run(*box.fields, "4", str(docs) + "/", "P")
    copied = {str(p.relative_to(home / "docs")): p.read_text() for p in (home / "docs").rglob("*") if p.is_file()}
    assert copied == {"a.txt": "a", "sub/b c.txt": "b", "odd\nname": "n", "link": "a"}
    assert box.log.read_text().count("['cp'") == 4
    assert "Copied 4 files" in out


def test_copy_asks_before_overwriting(box, home):
    (box.path / "f.txt").write_text("container")
    (home / "f.txt").write_text("host")
    assert "nothing was overwritten" in box.run(*box.fields, "4", "~/f.txt", "P", "n")
    assert (home / "f.txt").read_text() == "host"
    box.run(*box.fields, "4", "~/f.txt", "P", "y")
    assert (home / "f.txt").read_text() == "container"


def test_a_missing_path_is_reported(box):
    assert "No such path" in box.run(*box.fields, "4", "nowhere", "P")


def test_an_unknown_container_is_reported(box, home):
    out = box.run(*box.fields, "1", "gone", "S")
    assert "No such container: gone" in out
    assert "Container setup did not finish" in out
    assert not (home / "proj_start.tar").exists()


def test_an_unknown_commit_stops_setup(box, home):
    out = box.run(*box.fields, "3", "deadbeef", "S")
    assert "[FAIL] Check out deadbeef" in out
    assert "Use Clean before running Setup again" in out
    assert not (home / "proj_start.tar").exists()


@pytest.mark.parametrize("key,value,message", [
    ("1", "--privileged", "Enter a valid container ID"),
    ("2", "https://example.com/..", "Enter a valid repository URL"),
    ("3", "--force", "Enter a valid commit hash"),
])
def test_invalid_fields_never_reach_docker(box, key, value, message):
    assert message in box.run(*box.fields, key, value, "S")
    assert not box.log.exists()


def test_fields_are_not_run_by_a_shell(box, home):
    box.run(*box.fields, "4", "$(touch pwned)`touch pwned`'; touch pwned; '", "P")
    assert not list(home.rglob("pwned")) and not list(box.path.rglob("pwned"))


def test_escape_sequences_from_the_container_are_not_drawn(box):
    (box.path / "d").mkdir()
    (box.path / "d" / "x\x1b]0;title\x07").write_text("x")
    out = box.run(*box.fields, "4", "d", "P")
    assert "Copied 1 files" in out and "\x1b]0;" not in out


@pytest.mark.parametrize("keys", [["C"], ["C", "1"], ["C", "4", "x"]])
def test_end_of_input_ends_the_session(home, keys):
    r = glia(home, "status", stdin="".join(k + "\n" for k in keys), timeout=10)
    assert r.returncode == 0 and len(r.stdout) < 200_000
