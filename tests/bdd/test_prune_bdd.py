"""BDD scenarios for glia prune's guards."""
import shutil
import subprocess
import sys
from pathlib import Path

from bdd_support import GLIA, REPO_ROOT, age, env_for, glia, home, needs_glia
import pytest

pytestmark = needs_glia


def entry(home, name, years=2):
    path = home / "knowledge_base" / name
    path.mkdir(parents=True, exist_ok=True)
    age(path, years)
    return path


# ------------------------------------------------------------------------ ethics ---
@pytest.mark.parametrize("name", ["critical-core", "Critical-Core", "my-protected-data", "PROTECTED"])
def test_critical_and_protected_repositories_are_never_archived(home, name):
    kept, other = entry(home, name), entry(home, "ordinary")
    r = glia(home, "prune")
    assert r.returncode == 0 and f"BLOCKED ARCHIVE on {name}" in r.stdout
    assert kept.is_dir() and not other.exists()
    assert f"BLOCKED ARCHIVE" in (home / "audit.ledger").read_text()


# ------------------------------------------------------------------ dependencies ---
@pytest.mark.parametrize("name,line,dependency", [
    ("api", "fastapi==1.0", False), ("core", "core-js==3", False), ("app", "my_app", False), ("lib", "lib.extra", False),
    ("api", "api==1.0", True), ("api", '"api": "^1.0"', True), ("api", "require github.com/org/api v1.2.0", True),
    ("api", "<artifactId>api</artifactId>", True), ("api", "git+https://host/org/api.git@main", True),
    ("api", "fastapi and api", True), ("api", "uses api.", True), ("socket.io", "socket.io>=4", True),
])
def test_only_an_exact_name_is_a_dependency(home, name, line, dependency):
    user = home / "knowledge_base" / "user"
    user.mkdir(parents=True)
    (user / "requirements.txt").write_text(line + "\n")
    candidate = entry(home, name)
    assert glia(home, "prune").returncode == 0
    assert candidate.is_dir() == dependency


def test_a_repositorys_own_name_does_not_make_it_a_dependency(home):
    own = entry(home, "core")
    (own / "package.json").write_text('{"name": "core"}\n')
    age(own / "package.json")
    age(own)
    assert glia(home, "prune").returncode == 0
    assert not own.exists()


# --------------------------------------------------------------------- collisions ---
@pytest.mark.parametrize("taken", ["full", "empty", "file", "link"])
@pytest.mark.parametrize("flags", [[], ["--dry-run"]])
def test_a_taken_archive_name_is_left_and_the_rest_goes_on(home, taken, flags):
    first, clash, last = entry(home, "aa"), entry(home, "mm"), entry(home, "zz")
    archive = home / "repo_archive"
    archive.mkdir()
    place = archive / "mm"
    if taken in ("full", "empty"):
        place.mkdir()
    if taken == "full":
        (place / "f").write_text("archived before\n")
    elif taken == "file":
        place.write_text("a file\n")
    elif taken == "link":
        place.symlink_to("nowhere")
    r = glia(home, "prune", *flags)
    assert r.returncode == 5 and "Fatal" not in r.stderr
    assert "mm wasn't archived" in r.stdout
    assert clash.is_dir()
    assert first.exists() == last.exists() == bool(flags)
    if taken == "full":
        assert (place / "f").read_text() == "archived before\n"
    if not flags:
        assert "FAILED ARCHIVE" in (home / "audit.ledger").read_text()


# ------------------------------------------------------------------- archive limit ---
TEN_YEARS = 3653  # days, with the three leap days that ten years can have


def prune_with(tool, home):
    if tool == "glia":
        result = glia(home, "prune")
    else:
        result = subprocess.run([sys.executable, "-B", str(REPO_ROOT / "scripts" / "pruner.py")], capture_output=True,
                                text=True, cwd=str(home), env=env_for(home), timeout=30)
    return result


@pytest.mark.parametrize("tool", ["glia", "script"])
@pytest.mark.parametrize("days,archived", [(366, False), (3652, False), (3652.9, False), (3653.1, True), (4000, True)])
def test_this_repository_archives_at_ten_years(home, tool, days, archived):
    shutil.copy(REPO_ROOT / "config.yaml", home)
    kept = entry(home, "stale", days / 365)
    assert prune_with(tool, home).returncode == 0
    assert kept.exists() != archived
    assert (home / "repo_archive" / "stale").exists() == archived


@pytest.mark.parametrize("tool", ["glia", "script"])
@pytest.mark.parametrize("value", ["10y", "0", "-1", "", "3653.5", "99999999999999"])
def test_a_limit_that_is_not_a_number_of_days_prunes_nothing(home, tool, value):
    config = (REPO_ROOT / "config.yaml").read_text()
    assert f"age_threshold_days: {TEN_YEARS}" in config
    (home / "config.yaml").write_text(config.replace(f"age_threshold_days: {TEN_YEARS}", f"age_threshold_days: {value}"))
    kept = entry(home, "stale", 20)
    r = prune_with(tool, home)
    assert r.returncode != 0 and "age_threshold_days" in r.stdout + r.stderr
    assert kept.is_dir()


def test_glia_config_shows_the_limit(home):
    shutil.copy(REPO_ROOT / "config.yaml", home)
    assert glia(home, "config", "age_threshold_days").stdout.startswith(str(TEN_YEARS))


def test_without_a_limit_it_is_still_a_year(home):
    kept = entry(home, "stale", 1.01)
    assert glia(home, "prune").returncode == 0
    assert not kept.exists()


# ------------------------------------------------------------------------ dry run ---
MISTYPED = [["--dryrun"], ["--dry_run"], ["--Dry-Run"], ["-dry-run"], ["--dry"], ["-n"], ["dry-run"], ["--dry-run=false"],
            ["--dry-run", "extra"], ["--", "--dryrun"], ["--config", "other.yaml"], ["\u2014dry-run"], [""]]


@pytest.mark.parametrize("program", ["glia", "sorrel"])
@pytest.mark.parametrize("words", MISTYPED)
def test_a_mistyped_dry_run_is_refused(home, program, words):
    path = Path(GLIA).with_name(program + Path(GLIA).suffix)
    if not path.is_file():
        pytest.skip(f"{program} isn't built")
    kept = entry(home, "stale", 20)
    r = subprocess.run([str(path), "prune", *words], capture_output=True, text=True, cwd=str(home), env=env_for(home), timeout=15)
    assert r.returncode == 1 and "--dry-run" in r.stdout + r.stderr
    assert kept.is_dir() and not (home / "repo_archive").exists() and not (home / "audit.ledger").exists()


@pytest.mark.parametrize("words", [["--dry-run"], ["--", "--dry-run"], ["--dry-run="]])
def test_a_dry_run_still_runs_dry(home, words):
    kept = entry(home, "stale", 20)
    r = glia(home, "prune", *words)
    assert r.returncode == 0 and "[DRY RUN] Archiving" in r.stdout
    assert kept.is_dir() and not (home / "repo_archive").exists()


# ------------------------------------------------------------------------ file dates ---
def dated(root, years_of_files, directory_years):
    """A repository with files of those ages, in years, and every directory in it of the other."""
    root.mkdir(parents=True)
    for name, years in years_of_files.items():
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text("content\n")
        age(path, years)
    for folder in [*(found for found in root.rglob("*") if found.is_dir()), root]:
        age(folder, directory_years)
    return root


@pytest.mark.parametrize("tool", ["glia", "script"])
@pytest.mark.parametrize("files,directory,archived", [
    ({"README.md": 0}, 20, False),                          # rewritten today in a directory that is old
    ({"old.md": 20, "src/deep/changed.c": 0}, 20, False),   # the most recent file counts, however deep
    ({".freshness": 0, "old.md": 20}, 20, False),           # as the harvester writes
    ({"a.md": 20, "b.md": 9}, 20, False),                   # 9 years is under the limit
    ({"a.md": 20, "src/b.c": 11}, 0, True),                 # old files in a directory that was touched
    ({"a.md": 20, ".git/index": 0}, 20, True),              # git's own files aren't the repository's
    ({"a.md": 20, "sub/.git": 0}, 20, True),
    ({}, 20, True),                                         # without a file it is the directory's date
    ({}, 0, False),
    ({"ahead.md": -1}, 20, False),                          # a date to come isn't old
])
def test_the_age_is_the_date_of_the_most_recent_file(home, tool, files, directory, archived):
    shutil.copy(REPO_ROOT / "config.yaml", home)
    repository = dated(home / "knowledge_base" / "repo", files, directory)
    assert prune_with(tool, home).returncode == 0
    assert repository.exists() != archived


@pytest.mark.parametrize("tool", ["glia", "script"])
def test_a_link_to_a_recent_file_is_not_a_recent_file(home, tool):
    shutil.copy(REPO_ROOT / "config.yaml", home)
    repository = dated(home / "knowledge_base" / "repo", {"a.md": 20}, 20)
    (home / "recent.txt").write_text("outside\n")
    (repository / "link").symlink_to(home / "recent.txt")
    age(repository, 20)
    assert prune_with(tool, home).returncode == 0
    assert not repository.exists()
