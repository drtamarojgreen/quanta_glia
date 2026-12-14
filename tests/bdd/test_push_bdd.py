"""BDD scenarios for getting a container's changes to origin: extracting archives, using SSH and Push Changes.

The container is the stand-in docker of test_container_workspace_bdd. A stand-in ssh runs git's
commands against local repositories, so fetching and pushing over SSH are done for real.
"""
import os
import tarfile

from bdd_support import commit, env_for, git, glia, home, needs_glia
from test_container_workspace_bdd import DOCKER
from test_mouse_bdd import DOWN, open_terminal
import pytest

pytestmark = needs_glia

URL = "https://token@example.com/org/proj.git"
SSH_URL = "git@example.com:org/proj.git"
SSH = """#!/bin/sh
echo "$@" >> "$FAKE_SSH_LOG"
while [ $# -gt 1 ]; do shift; done
cd "$FAKE_SSH_ROOT" && eval "exec $1"
"""


@pytest.fixture
def site(home, tmp_path):
    """A container with proj set up in it and edited, and the remote it came from."""
    for name, text in (("docker", DOCKER), ("ssh", SSH)):
        path = tmp_path / "bin" / name
        path.parent.mkdir(exist_ok=True)
        path.write_text(text)
        path.chmod(0o755)
    remote = tmp_path / "srv" / "org" / "proj.git"
    remote.mkdir(parents=True)
    git(remote, "init", "-q", "--bare", "-b", "main")
    seed = tmp_path / "seed"
    git(tmp_path, "clone", "-q", str(remote), "seed")
    git(seed, "checkout", "-q", "-b", "main")
    for name in ("keep.txt", "edit.txt", "gone.txt"):
        commit(seed, name, "one\ntwo\nthree\n")
    git(seed, "push", "-q", "origin", "main")
    inside = tmp_path / "inside"
    inside.mkdir()
    git(inside, "clone", "-q", str(remote), "proj")
    start = git(seed, "rev-parse", "HEAD")
    git(inside / "proj", "checkout", "-q", "--detach", start)
    git(inside / "proj", "remote", "set-url", "origin", URL)
    (inside / "proj" / "edit.txt").write_text("one\nTWO\nthree\n")
    (inside / "proj" / "fresh file.txt").write_text("new\n")
    (inside / "proj" / "gone.txt").unlink()

    class Site:
        root, container = tmp_path, inside / "proj"
        base = start
        environment = dict(FAKE_HOME=str(inside), FAKE_LOG=str(tmp_path / "docker.log"), FAKE_SSH_ROOT=str(tmp_path / "srv"),
                           FAKE_SSH_LOG=str(tmp_path / "ssh.log"), TMPDIR=str(tmp_path / "tmp"),
                           PATH=f"{tmp_path / 'bin'}{os.pathsep}{os.environ['PATH']}")

        @staticmethod
        def on_main():
            return git(remote, "show", "--format=%s", "--name-status", "main").split("\n")

        @staticmethod
        def head():
            return git(remote, "rev-parse", "main")

        @staticmethod
        def push_to_main(name, text):
            commit(seed, name, text)
            git(seed, "push", "-q", "origin", "main")

        @staticmethod
        def plain(*keys):
            fields = [*["+"] * 20, "C", "1", "box1", "2", URL, "3", start]
            r = glia(home, "status", stdin="".join(k + "\n" for k in [*fields, *keys, "q", "q"]),
                     env=dict(env_for(home), **Site.environment))
            assert r.returncode == 0
            return r.stdout

    (tmp_path / "tmp").mkdir()
    (home / "glia_container.yaml").write_text(f'container_id: "box1"\nrepository_url: "{URL}"\ncommit_hash: "{start}"\n')
    return Site


def open_dialog(open_terminal, site, **options):
    t = open_terminal(**{"rows": 44, "columns": 120, **options}, **site.environment)
    t.click("C Container")
    t.wait("- Container Workspace -")
    t.send("U\r")
    t.wait("- Push Changes -")
    return t


# -------------------------------------------------------------------- pushing ---
def test_push_commits_the_changes_on_main(open_terminal, site):
    t = open_dialog(open_terminal, site)
    t.click("n Cancel")
    t.click("U Push Changes")
    t.wait("- Push Changes -")
    screen = "\n".join(t.screen())
    assert SSH_URL in screen and "3 of 3 files" in screen
    for row in ("[x] M edit.txt", "[x] D gone.txt", "[x] A fresh file.txt"):
        assert row in screen
    assert site.on_main()[0] == "change"      # nothing happens before agreeing
    t.click("y Push")
    t.wait("Pushed 3 files to main")
    assert site.on_main() == ["Update proj from container", "", "M\tedit.txt", "A\tfresh file.txt", "D\tgone.txt"]
    assert "example.com" in (site.root / "ssh.log").read_text() and "token" not in (site.root / "ssh.log").read_text()
    assert list((site.root / "tmp").iterdir()) == []


def test_files_are_toggled_with_x(open_terminal, site):
    t = open_dialog(open_terminal, site)
    t.send("x")
    t.wait("[ ] M edit.txt")
    t.send(DOWN * 2 + " ")
    t.wait("[ ] D gone.txt")
    t.send("x")
    t.wait("[x] D gone.txt")
    t.click("[x] D gone.txt")
    t.wait("[ ] D gone.txt")
    t.wait("1 of 3 files")
    t.send("y")
    t.wait("Pushed 1 file to main")
    assert site.on_main()[2:] == ["A\tfresh file.txt"]


def test_all_or_none_and_nothing_selected(open_terminal, site):
    t = open_dialog(open_terminal, site)
    before = site.head()
    t.send("a")
    t.wait("0 of 3 files")
    t.send("y")                               # does nothing without a file
    t.send("a")
    t.wait("3 of 3 files")
    t.click("n Cancel")
    t.wait("Container: ")
    assert site.head() == before and list((site.root / "tmp").iterdir()) == []


def test_the_message_is_edited_in_the_dialog(open_terminal, site):
    t = open_dialog(open_terminal, site)
    t.click("m Message")
    t.wait("The commit message. Enter accepts")
    row = next(i for i, line in enumerate(t.screen()) if "Update proj from container" in line)
    assert t.cursor()[0] == row
    t.send("\x15It's \"done\" $(now)\r")
    t.wait("Help: Commit the files marked x")
    t.send("\r")
    t.wait("Pushed 3 files")
    assert site.on_main()[0] == "It's \"done\" $(now)"


@pytest.mark.parametrize("leave", ["\x1b", "n"])
def test_the_push_dialog_can_be_left(open_terminal, site, leave):
    t = open_dialog(open_terminal, site)
    before = site.head()
    t.mouse(0, 1, 3)                          # the page behind can't be used
    t.send("q")
    t.pump(0.3)
    t.wait("- Push Changes -")
    t.send(leave)
    t.wait("Container: ")
    assert site.head() == before


def test_a_long_list_scrolls(open_terminal, site):
    for i in range(60):
        (site.container / f"many{i:02}.txt").write_text("x")
    t = open_dialog(open_terminal, site, rows=24, columns=80)
    t.wait("63 of 63 files")
    t.send(DOWN * 62)
    t.wait("many59.txt")
    t.send("x")
    t.wait("[ ] A many59.txt")
    t.send("y")
    t.wait("Pushed 62 files")                 # the result is in view on a small screen


def test_changes_go_on_top_of_a_newer_main(site):
    site.push_to_main("other.txt", "theirs\n")
    theirs = site.head()
    out = site.plain("U", "y")
    assert "Note: main has 1 newer commit(s)" in out and "Pushed 3 files" in out
    assert git(site.root / "srv" / "org" / "proj.git", "rev-parse", "main~1") == theirs


def test_a_conflict_pushes_nothing(site):
    site.push_to_main("edit.txt", "one\ntheirs\nthree\n")
    theirs = site.head()
    out = site.plain("U", "y")
    assert "[FAIL] Apply the commit to main" in out and "Nothing was pushed" in out
    assert site.head() == theirs


def test_pushed_changes_are_not_offered_again(site, home):
    site.plain("U", "y")
    assert "There are no changes that main doesn't have" in site.plain("U")
    (site.container / "later.txt").write_text("x")
    out = site.plain("A", "y", "U", "y")
    assert " 1 [x] A later.txt" in out and " 2 [" not in out
    assert site.on_main()[2:] == ["A\tlater.txt"]


def test_commits_made_in_the_container_are_included(site):
    git(site.container, "add", "-A")
    git(site.container, "commit", "-qm", "in the container")
    (site.container / "keep.txt").write_text("later\n")
    site.plain("U", "m All of it", "y")
    assert site.on_main() == ["All of it", "", "M\tedit.txt", "A\tfresh file.txt", "D\tgone.txt", "M\tkeep.txt"]


def test_push_without_a_terminal(site):
    before = site.head()
    assert "Commit on main and push to " + SSH_URL in site.plain("U", "")
    assert site.head() == before
    out = site.plain("U", "1", "3", "y")
    assert " 1 [ ] M edit.txt" in out
    assert site.on_main()[2:] == ["A\tfresh file.txt"]


def test_failures_are_explained(site, home):
    os.rename(site.root / "srv" / "org" / "proj.git", site.root / "srv" / "away.git")
    out = site.plain("U")
    assert "[FAIL] Fetch " + SSH_URL in out and "SSH keys" in out
    os.rename(site.root / "srv" / "away.git", site.root / "srv" / "org" / "proj.git")
    assert "There is no SSH form" in site.plain("2", "/local/repo", "U")
    other = git(site.root / "seed", "commit-tree", "HEAD^{tree}", "-m", "unrelated")
    assert "doesn't start from commit" in site.plain("3", other, "U")
    assert list((site.root / "tmp").iterdir()) == []


def poison(container, marker):
    """Everything in a repository that makes git run a command."""
    for hook in ("pre-commit", "post-checkout", "pre-push", "post-commit", "reference-transaction", "post-index-change"):
        path = container / ".git" / "hooks" / hook
        path.write_text(f"#!/bin/sh\ntouch {marker}\n")
        path.chmod(0o755)
    for key in ("core.fsmonitor", "core.sshCommand", "filter.x.clean", "diff.external", "core.pager", "credential.helper"):
        git(container, "config", key, f"touch {marker}; false")
    (container / ".gitattributes").write_text("* filter=x\n")


def test_a_hostile_container_runs_nothing_on_the_host(site, home):
    marker = site.root / "PWNED"
    nested = site.container / "nested"
    nested.mkdir()
    git(nested, "init", "-q")
    (nested / "n.txt").write_text("n")
    poison(nested, marker)
    poison(site.container, marker)
    (site.container / "\x1b]0;title\x07name").write_text("x")
    marker.unlink(missing_ok=True)
    out = site.plain("A", "U", "y")
    assert "to main as" in out and "\x1b]0;" not in out
    assert not marker.exists()


# ---------------------------------------------------------- workflow commands ---
def archive_of(directory, target):
    with tarfile.open(target, "w") as tar:
        tar.add(directory, directory.name)


def test_extract_and_ssh(site, home):
    marker = site.root / "PWNED"
    poison(site.container, marker)
    archive_of(site.container, home / "proj_end.tar")
    marker.unlink(missing_ok=True)
    (home / "out").mkdir()
    r = glia(home, "workflow", "extract", "proj_end.tar", "out")
    assert r.returncode == 0 and "Extracted to out/proj" in r.stdout and "glia workflow ssh out/proj" in r.stdout
    repo = home / "out" / "proj"
    assert (repo / "edit.txt").read_text() == "one\nTWO\nthree\n"
    assert git(repo, "config", "--get", "remote.origin.url") == URL
    r = glia(home, "workflow", "ssh", "out/proj")
    assert "origin is now " + SSH_URL in r.stdout
    assert git(repo, "remote", "get-url", "--push", "origin") == SSH_URL
    git(repo, "status")
    assert not marker.exists()


def test_extract_refuses_to_overwrite_or_escape(site, home):
    archive_of(site.container, home / "proj_end.tar")
    (home / "proj").mkdir()
    r = glia(home, "workflow", "extract", "proj_end.tar")
    assert r.returncode == 3 and "already exists" in r.stdout
    for name in ("../escape.txt", "a/../../escape.txt", "/tmp/escape.txt"):
        with tarfile.open(home / "bad.tar", "w") as tar:
            tar.addfile(tarfile.TarInfo(name))
        assert "doesn't hold a single directory" in glia(home, "workflow", "extract", "bad.tar").stdout
    with tarfile.open(home / "bad.tar", "w") as tar:      # a link out, and a file through it
        link = tarfile.TarInfo("x/out")
        link.type, link.linkname = tarfile.SYMTYPE, str(site.root)
        tar.addfile(link)
        tar.addfile(tarfile.TarInfo("x/out/escape.txt"))
    glia(home, "workflow", "extract", "bad.tar")
    assert not (site.root / "escape.txt").exists() and not (home.parent / "escape.txt").exists()
    (home / "text.tar").write_text("not a tar")
    assert "Unable to read text.tar" in glia(home, "workflow", "extract", "text.tar").stdout
    assert "No such archive" in glia(home, "workflow", "extract", "nope.tar").stdout
    assert glia(home, "workflow", "extract").returncode == 1


@pytest.mark.parametrize("url,ssh", [
    ("https://github.com/a/b.git", "git@github.com:a/b.git"), ("http://user:pw@host.example:8080/a/b/", "git@host.example:a/b"),
    ("git@github.com:a/b.git", "git@github.com:a/b.git"), ("ssh://git@host:2222/a/b.git", "ssh://git@host:2222/a/b.git"),
])
def test_ssh_converts_urls(home, url, ssh):
    repo = home / "repo"
    repo.mkdir()
    git(repo, "init", "-q")
    assert "Give the repository's URL" in glia(home, "workflow", "ssh", "repo").stdout
    for args in (["repo", url], [url]):
        r = glia(home, "workflow", "ssh", *args, cwd=repo if len(args) == 1 else home)
        assert r.returncode == 0
        assert git(repo, "config", "--get", "remote.origin.url") == ssh


@pytest.mark.parametrize("url", ["/local/path", "file:///x/y", "https://-oProxyCommand=x/a", "ext::sh -c x", "https://host"])
def test_ssh_refuses_other_urls(home, url):
    repo = home / "repo"
    repo.mkdir()
    git(repo, "init", "-q")
    assert glia(home, "workflow", "ssh", "repo", url).returncode == 1
    assert "remote" not in (repo / ".git" / "config").read_text()


def test_workflow_help_has_the_commands(home):
    out = glia(home, "workflow", "--help").stdout
    assert "workflow extract ARCHIVE [DIR]" in out and "workflow ssh [DIR] [URL]" in out
    assert "Push Changes" in glia(home, "--help").stdout


# -------------------------------------------------------------------- quitting ---
@pytest.mark.parametrize("ask", ["q\r", "Q\r", "click"])
def test_quitting_asks_first(open_terminal, ask):
    t = open_terminal()
    for answer in ("\x1b", "n", "\r"):        # Stay is highlighted
        t.click("Q Quit") if ask == "click" else t.send(ask)
        t.wait("- Quit -")
        t.send(answer)
        t.wait("Glia: ")
    t.click("Q Quit") if ask == "click" else t.send(ask)
    t.click("y Quit")
    assert t.process.wait(timeout=8) == 0


def test_quitting_from_the_container_page(open_terminal):
    t = open_terminal()
    t.click("C Container")
    t.click("1 Container ID")
    t.send("box1\r")
    t.click("Q Quit")
    t.wait("changes that aren't saved")
    t.send("n")
    t.wait("Container: ")                     # still on the page
    t.click("Q Quit")
    t.wait("- Quit -")
    t.send("y")
    assert t.process.wait(timeout=8) == 0
