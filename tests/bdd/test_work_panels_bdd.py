"""BDD scenarios for the Sips and VisionLint panels, and for Update Local on the Workspace."""
import os
import shutil
import subprocess
from pathlib import Path

from bdd_support import GLIA, REPO_ROOT, env_for, git, glia, home, needs_glia
from test_mouse_bdd import open_terminal
import pytest

pytestmark = needs_glia

LEDGER = """# Checkouts

- Artifacts: src/a.cpp, src/b.cpp
- Measurement: count = 2
- Observation: first_sip = 1, second_sip = 1, undone_sip = 0

- Artifacts: docs/plan.md
- Observation: the plan is written down

## Completed Sips:

-   **`third` Sip:** Did the third thing.
    -   *Artifacts:* `c.cpp`
    -   *Observation:* `third_count = 3`
-   **FAILED SIP: `fourth`**
    -   *Result:* Failed (too much at once).

## Lessons Learned:

-   **Sip Discipline is Paramount:** One capability for each sip.

```
- card: an example in a fence
  observation: ignored
```

- card: fifth
  sip_measurements: exit_code_0
  observation: created_count = 1
"""


def companion(name):
    path = Path(GLIA).with_name(name + Path(GLIA).suffix)
    if not path.is_file():
        pytest.skip(f"{name} isn't built")
    return str(path)


def run(home, program, *args, stdin="", cwd=None):
    return subprocess.run([companion(program), *args], input=stdin, capture_output=True, text=True, errors="replace",
                          cwd=str(cwd or home), env=env_for(home), timeout=30)


def write(root, name, content):
    path = Path(root) / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(content if isinstance(content, bytes) else content.encode())
    return path


def save(repo, message="change"):
    git(repo, "add", "-A")
    git(repo, "commit", "-qm", message)


@pytest.fixture
def pair(tmp_path):
    """A source directory that isn't a repository, and a local one with a remote and an upstream."""
    remote = tmp_path / "remote.git"
    remote.mkdir()
    git(remote, "init", "-q", "--bare", "-b", "main")
    local = tmp_path / "local"
    git(tmp_path, "clone", "-q", str(remote), "local")
    git(local, "checkout", "-q", "-b", "main")
    write(local, "letters.txt", "a\nb\nc\nd\ne\n")
    write(local, "other.txt", "one\n")
    write(local, "keep.txt", "kept\n")
    write(local, ".gitignore", "*.log\nbin/\n")
    save(local, "initial")
    git(local, "push", "-q", "-u", "origin", "main")
    source = tmp_path / "source"
    shutil.copytree(local, source, ignore=shutil.ignore_patterns(".git"))
    return source, local


def upstream(local):
    revision = git(local, "ls-remote", "origin", "refs/heads/main").split()[0]
    return revision


def track(local, name, content, source=None):
    """A file that is committed and pushed, and in the source as well if that is given."""
    path = write(local, name, content)
    save(local)
    git(local, "push", "-q")
    if source:
        write(source, name, content)
    return path


def snapshot(root):
    found = {}
    for path in sorted(Path(root).rglob("*")):
        info = path.lstat()
        found[str(path)] = (info.st_mode, info.st_mtime_ns, path.read_bytes() if path.is_file() else None)
    return found


def update(home, pair, *options, stdin=""):
    result = glia(home, "update-local", str(pair[0]), str(pair[1]), *options, stdin=stdin)
    return result


def head(repo):
    revision = git(repo, "rev-parse", "HEAD")
    return revision


def committed(repo):
    names = sorted(git(repo, "show", "--format=", "--name-only", "HEAD").split("\n"))
    return names


def changes(repo):
    status = git(repo, "status", "--porcelain", "--untracked-files=all")
    return status


# ------------------------------------------------------------------------- sips ---
def test_every_form_of_checkout_is_read(home):
    write(home, "ledger.md", LEDGER)
    r = run(home, "sorrel", "sips", "ledger.md", "--porcelain")
    assert r.returncode == 0
    names = [row.split("\t")[2] for row in r.stdout.splitlines() if row.startswith("sip\t")]
    assert names == ["first_sip", "second_sip", "the plan is written down", "third Sip", "fifth"]
    assert "failed\t2" in r.stdout


def test_a_ledger_with_windows_line_endings_reads_the_same(home):
    write(home, "unix.md", LEDGER)
    write(home, "windows.md", "﻿" + LEDGER.replace("\n", "\r\n"))
    rows = [run(home, "sorrel", "sips", name, "--porcelain").stdout.splitlines()[1:] for name in ("unix.md", "windows.md")]
    assert rows[0] == rows[1]


@pytest.mark.parametrize("where", ["tests/sdd/sorrel_checkouts.md", "sdd/sorrel_checkouts.md", "sorrel_checkout.md"])
def test_the_ledger_is_found(home, where):
    git(home, "init", "-q")
    write(home, where, LEDGER)
    assert "sips_completed_count = 5" in run(home, "sorrel", "sips").stdout


def test_listing_sips_writes_nothing(home):
    write(home, "ledger.md", LEDGER)
    before = sorted(home.rglob("*"))
    assert run(home, "sorrel", "sips", "ledger.md").returncode == 0
    assert sorted(home.rglob("*")) == before


def test_no_ledger_is_an_error(home):
    git(home, "init", "-q")
    r = run(home, "sorrel", "sips")
    assert r.returncode != 0 and "There is no sorrel_checkouts.md" in r.stderr


def test_this_repositorys_ledger_has_both_histories(home):
    out = run(home, "sorrel", "sips", str(REPO_ROOT)).stdout
    assert "glia_modular_xml_sip" in out and "card_runner_situational_facts_operational" in out


def test_the_sips_page_in_plain_mode(home):
    companion("sorrel")
    write(home, "ledger.md", LEDGER)
    out = glia(home, "status", stdin="$\nfile:ledger.md\nsip:4\nq\nq\n").stdout
    assert "Completed: 5  Failed, not shown: 2" in out and "third_count = 3" in out


def test_the_sips_page_in_a_terminal(open_terminal, home):
    companion("sorrel")
    git(home, "init", "-q")
    write(home, "tests/sdd/sorrel_checkouts.md", LEDGER)
    t = open_terminal()
    t.pick("$ Sips")
    assert any("second_sip" in row for row in t.wait("first_sip"))
    t.click("third Sip")
    t.wait("third_count = 3")
    t.click("third Sip")
    t.wait("Did the third thing.")


def test_a_sorrel_in_the_current_directory_is_not_run(home, tmp_path):
    alone = tmp_path / "alone"
    alone.mkdir()
    program = shutil.copy(GLIA, alone)
    planted = write(home, "sorrel", "#!/bin/sh\ntouch was-run\n")
    planted.chmod(0o755)
    env = dict(env_for(home), PATH=os.pathsep.join([".", "", "/usr/bin", "/bin"]))
    r = subprocess.run([program, "status"], input="$\nq\nq\n", capture_output=True, text=True, errors="replace",
                       cwd=str(home), env=env, timeout=30)
    assert "wasn't found beside glia" in r.stdout
    assert not (home / "was-run").exists()


# ------------------------------------------------------------------- visionlint ---
def test_the_report_changes_nothing(home):
    write(home, "build.log", "a.c:3:1: error: broken\nb.c:4: warning: unused\nfine\n")
    before = sorted(home.rglob("*"))
    r = run(home, "visionlint", "--report", "build.log")
    assert r.returncode == 0
    assert "summary\terrors\t1" in r.stdout and "summary\twarnings\t1" in r.stdout
    assert "finding\tERROR\ta.c\t3\ta.c:3:1: error: broken" in r.stdout
    assert sorted(home.rglob("*")) == before


def test_the_report_reads_standard_input(home):
    assert "summary\terrors\t1" in run(home, "visionlint", "--report", "-", stdin="x.c:1: error: y\n").stdout


@pytest.mark.parametrize("name", ["missing.log", "."])
def test_an_unreadable_log_is_not_a_clean_one(home, name):
    r = run(home, "visionlint", "--report", name)
    assert r.returncode == 2 and not r.stdout


@pytest.mark.parametrize("line", ["x" * 200000 + " error", "a.c:99999999999999: error: far"])
def test_unusual_lines_are_survived(home, line):
    write(home, "odd.log", line + "\n")
    r = run(home, "visionlint", "--report", "odd.log")
    assert r.returncode == 0 and "summary\terrors\t1" in r.stdout


def test_the_visionlint_page_in_plain_mode(home):
    companion("visionlint")
    write(home, "build.log", "a.c:3:1: error: broken\n")
    out = glia(home, "status", stdin="@\nlog:build.log\nq\nq\n").stdout
    assert "Errors: 1  Warnings: 0" in out and "[ERROR] a.c:3:1: error: broken" in out


def test_the_visionlint_page_in_a_terminal(open_terminal, home):
    companion("visionlint")
    write(home, "build.log", "a.c:3:1: error: broken\n")
    t = open_terminal()
    t.pick("@ VisionLint")
    t.wait("VisionLint Results")
    t.send("l\r")
    t.wait("VisionLint log file")
    t.send("build.log\r")
    t.click("a.c:3:1: error: broken")
    t.wait("- Finding 1 -")


def test_fixes_are_tried_only_after_agreeing(home):
    companion("visionlint")
    write(home, "project/a.c", "one\ntwo\nthree\n")
    write(home, "project/Makefile", f"all:\n\ttouch {home / 'make-ran'}\n")
    write(home, "build.log", "a.c:1: error: broken\n")
    steps = "@\nlog:build.log\nsrc:project\nx\n"
    glia(home, "status", stdin=steps + "n\nq\nq\n")
    assert not (home / "make-ran").exists()
    out = glia(home, "status", stdin=steps + "y\nq\nq\n").stdout
    assert (home / "make-ran").exists() and "[builds]" in out
    assert (home / "project" / "a.c").read_text() == "one\ntwo\nthree\n"
    assert not (home / "data" / "test_runs.csv").exists()


def test_a_log_cannot_write_outside_the_copy(home):
    work = home / "work"
    victim = write(home, "runs/victim.c", "kept\nkept\nkept\n")
    write(work, "config.yaml", f'temp_base_dir: "{home / "runs"}"\n')
    for name in ("resolutions", "alternative_types", "extraction_patterns"):
        write(work, f"{name}.yaml", "")
    write(work, "build.log", "../victim.c:1:1: error: x\n")
    write(home, "project/Makefile", "all:\n\ttrue\n")
    r = run(home, "visionlint", "build.log", str(home / "project"), cwd=work)
    assert r.returncode == 0 and "outside the project" in r.stderr
    assert victim.read_text() == "kept\nkept\nkept\n"


# ----------------------------------------------------------------- update local ---
def test_a_plain_directory_is_mirrored_and_committed(home, pair):
    source, local = pair
    write(source, "letters.txt", "A\n")
    write(source, "dir/deep/added.txt", "hello\n")
    (source / "other.txt").unlink()
    assert update(home, pair, "--yes").returncode == 0
    assert committed(local) == ["dir/deep/added.txt", "letters.txt", "other.txt"]
    assert not (local / "other.txt").exists() and (local / "letters.txt").read_text() == "A\n"
    assert changes(local) == ""


def test_a_commit_follows_on_from_upstream_and_is_not_pushed(home, pair):
    source, local = pair
    before = upstream(local)
    write(source, "other.txt", "two\n")
    assert "main -> origin/main" in update(home, pair, "--yes").stdout
    assert upstream(local) == before and git(local, "rev-parse", "HEAD~1") == before
    git(local, "push", "-q")
    assert upstream(local) == head(local)


def test_committed_local_changes_are_replaced_not_merged(home, pair):
    source, local = pair
    track(local, "letters.txt", "a\nb\nc\nd\nLOCAL\n")
    write(source, "letters.txt", "SOURCE\nb\nc\nd\ne\n")
    assert "  M letters.txt" in update(home, pair, "--yes").stdout
    assert (local / "letters.txt").read_text() == "SOURCE\nb\nc\nd\ne\n"


def test_being_behind_upstream_is_said(home, pair, tmp_path):
    source, local = pair
    git(tmp_path, "clone", "-q", str(tmp_path / "remote.git"), "someone")
    track(tmp_path / "someone", "theirs.txt", "x\n")
    git(local, "fetch", "-q")
    write(source, "other.txt", "two\n")
    assert "is 1 behind origin/main" in update(home, pair, "--dry-run").stdout


def test_the_source_is_never_written(home, pair):
    source, local = pair
    write(source, "other.txt", "two\n")
    before = snapshot(source)
    assert update(home, pair, "--yes").returncode == 0
    assert snapshot(source) == before


def test_what_the_source_ignores_is_not_copied(home, pair):
    source, local = pair
    write(source, "bin/program", b"\x7fELF" + bytes(60))
    write(source, "run.log", "noise\n")
    write(source, "nested/.gitignore", "secret.env\n")
    write(source, "nested/secret.env", "very secret\n")
    secret = git(local, "hash-object", str(source / "nested" / "secret.env"))
    r = update(home, pair, "--yes")
    assert r.returncode == 0 and "Ignored in the source, not copied:" in r.stdout
    assert committed(local) == ["nested/.gitignore"]
    assert secret not in git(local, "cat-file", "--batch-all-objects", "--batch-check")


def test_rules_that_the_update_brings_hold_at_once(home, pair):
    source, local = pair
    write(source, ".gitignore", "*.log\nbin/\n*.secret\n")
    write(source, "api.secret", "hidden\n")
    assert update(home, pair, "--yes").returncode == 0
    assert committed(local) == [".gitignore"]


def test_a_file_that_is_no_longer_ignored_is_added_at_once(home, pair):
    source, local = pair
    write(source, ".gitignore", "bin/\n")
    write(source, "wanted.log", "now tracked\n")
    assert update(home, pair, "--yes").returncode == 0
    assert committed(local) == [".gitignore", "wanted.log"]


@pytest.mark.parametrize("present", [True, False])
def test_ignored_files_that_are_tracked_are_neither_replaced_nor_removed(home, pair, present):
    source, local = pair
    write(local, "bin/tool.sh", "committed\n")
    git(local, "add", "-f", "bin/tool.sh")
    git(local, "commit", "-qm", "tool")
    if present:
        write(source, "bin/tool.sh", "built\n")
    write(source, "other.txt", "two\n")
    assert update(home, pair, "--yes").returncode == 0
    assert (local / "bin" / "tool.sh").read_text() == "committed\n"


@pytest.mark.parametrize("name,content", [
    ("program", b"\x7fELF" + bytes(60)), ("module.o", b"object"), ("library.so.1", b"library"),
    ("archive", b"!<arch>\nrest"), ("tool.exe", b"program"), ("mach", b"\xcf\xfa\xed\xfe" + bytes(60)),
])
def test_compiled_files_are_left_out_even_if_nothing_ignores_them(home, pair, name, content):
    source, local = pair
    write(source, name, content)
    write(source, "image.png", b"\x89PNG\r\n\x1a\n" + bytes(30))
    r = update(home, pair, "--yes")
    assert r.returncode == 0 and "is a compiled file" in r.stdout
    assert committed(local) == ["image.png"]


def test_the_local_rules_hold_if_the_source_has_none(home, pair):
    source, local = pair
    (source / ".gitignore").unlink()
    write(source, "run.log", "noise\n")
    write(source, "other.txt", "two\n")
    assert update(home, pair, "--yes").returncode == 0
    assert committed(local) == ["other.txt"] and (local / ".gitignore").exists()


def test_the_local_repositorys_own_excludes_hold(home, pair):
    source, local = pair
    write(local, ".git/info/exclude", "mine.txt\n")
    write(source, "mine.txt", "x\n")
    write(source, "other.txt", "two\n")
    assert update(home, pair, "--yes").returncode == 0
    assert committed(local) == ["other.txt"]


def test_untracked_local_files_are_never_removed(home, pair):
    source, local = pair
    write(local, "notes.txt", "mine\n")
    write(local, "run.log", "mine\n")
    write(source, "other.txt", "two\n")
    assert update(home, pair, "--yes").returncode == 0
    assert (local / "notes.txt").exists() and (local / "run.log").exists()


def test_uncommitted_local_work_is_never_written_over(home, pair):
    source, local = pair
    write(source, "other.txt", "two\n")
    write(source, "added.txt", "theirs\n")
    (source / "keep.txt").unlink()
    write(local, "other.txt", "my work\n")
    write(local, "added.txt", "mine\n")
    write(local, "keep.txt", "my edit\n")
    r = update(home, pair, "--yes")
    assert r.returncode == 5 and r.stdout.count("has uncommitted local changes") == 3
    assert (local / "other.txt").read_text() == "my work\n" and (local / "added.txt").read_text() == "mine\n"
    assert (local / "keep.txt").read_text() == "my edit\n"


def test_an_ignored_local_file_in_the_way_is_not_written_over(home, pair):
    source, local = pair
    write(source, ".gitignore", "bin/\n")
    write(source, "wanted.log", "theirs\n")
    write(local, "wanted.log", "mine\n")
    assert update(home, pair, "--yes").returncode == 5
    assert (local / "wanted.log").read_text() == "mine\n"


def test_what_else_is_staged_stays_staged(home, pair):
    source, local = pair
    write(local, "mine.txt", "staged\n")
    git(local, "add", "mine.txt")
    write(source, "other.txt", "two\n")
    assert update(home, pair, "--yes").returncode == 0
    assert committed(local) == ["other.txt"]
    assert changes(local) == "A  mine.txt"


def test_updates_can_follow_each_other(home, pair):
    source, local = pair
    for text in ("two\n", "three\n", "one\n", "four\n"):
        write(source, "other.txt", text)
        assert update(home, pair, "--yes").returncode == 0
        assert (local / "other.txt").read_text() == text
    assert "Nothing to update" in update(home, pair, "--yes").stdout


def test_removing_most_of_the_files_needs_more_than_yes(home, pair):
    source, local = pair
    for name in ("letters.txt", "other.txt", "keep.txt"):
        (source / name).unlink()
    r = update(home, pair, "--yes")
    assert r.returncode == 1 and "--remove-many" in r.stdout and (local / "keep.txt").exists()
    update(home, pair, stdin="y\nn\n")
    assert (local / "keep.txt").exists()
    assert update(home, pair, "--yes", "--remove-many").returncode == 0
    assert not (local / "keep.txt").exists()


def test_an_empty_source_removes_nothing(home, pair):
    source, local = pair
    shutil.rmtree(source)
    source.mkdir()
    assert update(home, pair, "--yes", "--remove-many").returncode == 1
    assert (local / "keep.txt").exists()


def test_a_source_without_dotfiles_does_not_remove_them(home, pair):
    source, local = pair
    track(local, ".github/ci.yml", "on: push\n")
    (source / ".gitignore").unlink()
    write(source, "other.txt", "two\n")
    assert update(home, pair, "--yes").returncode == 0
    assert (local / ".github" / "ci.yml").exists()


@pytest.mark.skipif(hasattr(os, "geteuid") and os.geteuid() == 0, reason="root reads everything")
def test_a_folder_that_cannot_be_read_is_not_taken_for_removed(home, pair):
    source, local = pair
    track(local, "locked/file.txt", "x\n", source)
    (source / "locked").chmod(0)
    r = update(home, pair, "--yes")
    (source / "locked").chmod(0o755)
    assert r.returncode == 1 and (local / "locked" / "file.txt").exists()


def test_a_source_that_lost_its_executable_bits_keeps_the_local_ones(home, pair):
    source, local = pair
    tool = track(local, "tool.sh", "#!/bin/sh\n")
    tool.chmod(0o755)
    save(local)
    write(source, "tool.sh", "#!/bin/sh\necho changed\n")
    assert update(home, pair, "--yes").returncode == 0
    assert git(local, "ls-files", "-s", "tool.sh").startswith("100755") and changes(local) == ""


def test_a_drive_where_everything_is_executable_changes_no_modes(home, pair):
    source, local = pair
    for path in source.iterdir():
        path.chmod(0o755)
    write(source, "added.txt", "x\n").chmod(0o755)
    assert update(home, pair, "--yes").returncode == 0
    assert committed(local) == ["added.txt"]
    assert git(local, "ls-files", "-s", "added.txt").startswith("100644")


def test_line_endings_that_were_committed_stay(home, pair):
    source, local = pair
    track(local, "windows.txt", "one\r\ntwo\r\n", source)
    git(local, "config", "core.autocrlf", "true")
    assert "update_changes_count = 0" in update(home, pair, "--dry-run").stdout


def test_a_directory_in_the_place_of_a_file(home, pair):
    source, local = pair
    (source / "other.txt").unlink()
    write(source, "other.txt/inside.txt", "inside\n")
    assert update(home, pair, "--yes").returncode == 0
    assert (local / "other.txt" / "inside.txt").exists() and changes(local) == ""


def test_a_file_in_the_place_of_a_directory(home, pair):
    source, local = pair
    track(local, "place/inside.txt", "x\n", source)
    shutil.rmtree(source / "place")
    write(source, "place", "a file now\n")
    assert update(home, pair, "--yes").returncode == 0
    assert (local / "place").read_text() == "a file now\n" and changes(local) == ""


def test_a_file_does_not_replace_a_directory_that_holds_untracked_work(home, pair):
    source, local = pair
    track(local, "place/inside.txt", "x\n", source)
    write(local, "place/mine.txt", "mine\n")
    shutil.rmtree(source / "place")
    write(source, "place", "a file now\n")
    assert update(home, pair, "--yes").returncode == 5
    assert (local / "place" / "mine.txt").read_text() == "mine\n"


def test_binary_files_modes_links_and_unusual_names(home, pair):
    source, local = pair
    names = ["with space.txt", ":colon.txt", "-dash.txt", "caf\u00e9.txt", "q'uote\".txt", "star*.txt", "$(touch pwned).txt"]
    for name in names:
        write(source, name, name + "\n")
    write(source, "image.bin", bytes(range(256)) * 20)
    write(source, "tool.sh", "#!/bin/sh\n").chmod(0o755)
    (source / "link").symlink_to("other.txt")
    assert update(home, pair, "--yes").returncode == 0
    assert committed(local) and changes(local) == "" and not (home / "pwned").exists()
    for name in names + ["image.bin"]:
        assert (local / name).read_bytes() == (source / name).read_bytes()
    assert os.readlink(local / "link") == "other.txt"
    assert os.access(local / "tool.sh", os.X_OK) and not os.access(local / "image.bin", os.X_OK)


def test_nothing_is_written_through_a_link(home, pair, tmp_path):
    source, local = pair
    outside = tmp_path / "outside"
    outside.mkdir()
    write(source, "linked/file.txt", "x\n")
    (local / "linked").symlink_to(outside)
    assert update(home, pair, "--yes").returncode == 5
    assert list(outside.iterdir()) == []


def test_a_directory_replaces_a_link_that_the_source_dropped(home, pair):
    source, local = pair
    write(local, "real/a.txt", "a\n")
    (local / "linked").symlink_to("real")
    save(local)
    write(source, "real/a.txt", "a\n")
    write(source, "linked/b.txt", "b\n")
    assert update(home, pair, "--yes").returncode == 0
    assert not (local / "linked").is_symlink() and (local / "linked" / "b.txt").exists()
    assert not (local / "real" / "b.txt").exists() and changes(local) == ""


@pytest.mark.parametrize("target", ["keep.txt", "place"])
def test_a_link_in_the_place_of_a_directory(home, pair, target):
    source, local = pair
    track(local, "place/inside.txt", "x\n", source)
    shutil.rmtree(source / "place")
    (source / "place").symlink_to(target)
    assert update(home, pair, "--yes").returncode == 0
    assert os.readlink(local / "place") == target and changes(local) == ""


def test_a_repository_inside_the_source_is_left_out(home, pair):
    source, local = pair
    write(source, "vendor/file.txt", "x\n")
    git(source / "vendor", "init", "-q")
    save(source / "vendor")
    write(source, "other.txt", "two\n")
    assert update(home, pair, "--yes").returncode == 0
    assert committed(local) == ["other.txt"]


def test_a_source_that_is_a_repository_works_as_well(home, pair):
    source, local = pair
    git(source, "init", "-q")
    write(source, ".git/info/exclude", "private.txt\n")
    write(source, "private.txt", "x\n")
    write(source, "other.txt", "two\n")
    assert update(home, pair, "--yes").returncode == 0
    assert committed(local) == ["other.txt"]


def test_each_question_can_be_declined(home, pair):
    source, local = pair
    write(source, "other.txt", "two\n")
    start = head(local)
    update(home, pair, stdin="n\n")
    assert changes(local) == "" and head(local) == start
    update(home, pair, stdin="y\nn\n")
    assert (local / "other.txt").read_text() == "two\n" and head(local) == start
    r = update(home, pair, stdin="y\ny\nMy message\n")
    assert "  = other.txt" in r.stdout
    assert git(local, "log", "-1", "--format=%s") == "My message" and changes(local) == ""


def test_the_end_of_input_writes_nothing(home, pair):
    write(pair[0], "other.txt", "two\n")
    update(home, pair)
    assert (pair[1] / "other.txt").read_text() == "one\n"


def test_a_commit_that_fails_says_so(home, pair):
    source, local = pair
    hook = write(local, ".git/hooks/pre-commit", "#!/bin/sh\necho refused by hook >&2\nexit 1\n")
    hook.chmod(0o755)
    write(source, "other.txt", "two\n")
    r = update(home, pair, "--yes")
    assert r.returncode != 0 and "refused by hook" in r.stdout
    hook.unlink()
    assert update(home, pair, "--yes").returncode == 0 and changes(local) == ""


@pytest.mark.parametrize("options", [["--dryrun"], ["--yes", "extra"], ["--dry-run", "extra"]])
def test_a_mistyped_option_writes_nothing(home, pair, options):
    write(pair[0], "other.txt", "two\n")
    assert update(home, pair, *options).returncode == 1
    assert (pair[1] / "other.txt").read_text() == "one\n"


def test_only_a_separate_directory_and_a_repository_are_accepted(home, pair, tmp_path):
    source, local = pair
    (local / "sub").mkdir()
    plain = tmp_path / "plain"
    plain.mkdir()
    for args in ((local, local), (local / "sub", local), (source, local / "sub"), (source, plain), (source, tmp_path / "absent"),
                 (tmp_path, local)):
        assert glia(home, "update-local", *map(str, args), "--yes").returncode == 1


def test_a_repository_in_a_merge_is_refused(home, pair):
    write(pair[1], ".git/MERGE_HEAD", head(pair[1]) + "\n")
    assert "middle of a merge" in update(home, pair, "--yes").stdout


def test_update_local_from_the_workspace_in_plain_mode(home, pair):
    source, local = pair
    write(source, "other.txt", "two\n")
    out = glia(home, "status", stdin=f"2\nU\n{source}\n{local}\ny\ny\n\nq\n").stdout
    assert "Updated and committed locally. Files: 1" in out
    assert committed(local) == ["other.txt"]


def test_u_is_only_the_workspaces(home):
    assert "Unknown command: U" in glia(home, "status", stdin="U\n3\nq\n").stdout


def test_the_update_local_button(open_terminal, pair):
    source, local = pair
    write(source, "other.txt", "two\n")
    t = open_terminal()
    t.pick("2 Workspace")
    t.click("U Update Local")
    t.wait("Update Local: source directory")
    t.send(f"{source}\r")
    t.wait("Update Local: local directory")
    t.send(f"{local}\r")
    t.wait("other.txt")
    t.send("y")
    t.wait("- Commit Locally -")
    assert head(local) == upstream(local)
    t.send("m")
    t.wait("Commit message")
    t.send("From the button\r")
    t.wait("From the button")
    t.send("y")
    t.wait("Updated and committed")
    assert git(local, "log", "-1", "--format=%s") == "From the button"
    assert committed(local) == ["other.txt"]


def test_escape_leaves_update_local_without_writing(open_terminal, pair):
    source, local = pair
    write(source, "other.txt", "two\n")
    t = open_terminal()
    t.pick("2 Workspace")
    t.click("U Update Local")
    t.wait("Update Local: source directory")
    t.send(f"{source}\r")
    t.wait("Update Local: local directory")
    t.send(f"{local}\r")
    t.wait("other.txt")
    t.send("\x1b")
    t.wait("F10 opens")
    assert (local / "other.txt").read_text() == "one\n"


def test_the_button_asks_again_before_removing_most_files(open_terminal, pair):
    source, local = pair
    for name in ("letters.txt", "other.txt", "keep.txt"):
        (source / name).unlink()
    t = open_terminal()
    t.pick("2 Workspace")
    t.click("U Update Local")
    t.wait("Update Local: source directory")
    t.send(f"{source}\r")
    t.wait("Update Local: local directory")
    t.send(f"{local}\r")
    t.wait("removed: 3")
    t.send("y")
    t.wait("- Many Removals -")
    t.send("n")
    t.wait("F10 opens")
    assert (local / "keep.txt").exists()
