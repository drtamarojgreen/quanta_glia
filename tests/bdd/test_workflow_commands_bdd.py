"""BDD scenarios for the glia workflow, taskbox, review and clean commands.

The scenarios drive the compiled ``glia`` binary. Set GLIA_BIN to its path or
build it into ./build (``cmake -S . -B build && cmake --build build --target glia``).
Every scenario runs against an isolated HOME / GLIA_HOME.
"""
import datetime
import os
import shutil
import subprocess
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parents[2]


def _find_glia():
    candidates = [os.environ.get("GLIA_BIN"), REPO_ROOT / "build" / "glia", shutil.which("glia")]
    for c in candidates:
        if c and Path(c).is_file() and os.access(c, os.X_OK):
            return str(c)
    return None


GLIA = _find_glia()
pytestmark = pytest.mark.skipif(GLIA is None, reason="glia binary not built (set GLIA_BIN)")


@pytest.fixture
def home(tmp_path):
    h = tmp_path / "home"
    h.mkdir()
    return h


def env_for(home):
    return dict(os.environ, HOME=str(home), GLIA_HOME=str(home / ".glia"), COLUMNS="100")


def glia(home, *args, stdin="", env=None):
    return subprocess.run([GLIA, *args], input=stdin, capture_output=True, text=True,
                          cwd=str(home), env=env or env_for(home), timeout=30)


def workflow_md(home):
    return (home / ".glia" / "workflow" / "workflow.md").read_text()


def section(md, name):
    lines, inside = [], False
    for line in md.splitlines():
        if line.startswith("#"):
            inside = line.lstrip("#").strip() == name
            continue
        if inside and line.strip():
            lines.append(line)
    return lines


# --------------------------------------------------------------- workflow ---
def test_workflow_status_creates_default_sdlc_workflow(home):
    # GIVEN no ~/.glia/workflow directory
    assert not (home / ".glia").exists()
    # WHEN the user checks the workflow status
    r = glia(home, "workflow")
    # THEN the directory and a C++ SDLC workflow are created
    assert r.returncode == 0, r.stderr
    md = workflow_md(home)
    for heading in ("requirements", "design", "development", "test", "maintenance"):
        assert f"# {heading}" in md
    assert "C++" in md
    assert all(l[:2] in ("* ", "- ") for l in md.splitlines() if l and not l.startswith("#"))
    assert "Progress: 0/" in r.stdout


def test_workflow_edit_replaces_second_development_line(home):
    glia(home, "workflow")
    r = glia(home, "workflow", "edit", "dev2", "Add XML parser.")
    assert r.returncode == 0
    assert section(workflow_md(home), "development")[1] == "- Add XML parser."


def test_workflow_interactive_edit_saves_on_carriage_return(home):
    glia(home, "workflow")
    r = glia(home, "workflow", "edit", stdin="\nRefined requirement\n:q\n")
    assert r.returncode == 0
    assert section(workflow_md(home), "requirements")[1] == "- Refined requirement"


def test_workflow_delete_first_requirement(home):
    glia(home, "workflow")
    before = section(workflow_md(home), "requirements")
    assert glia(home, "workflow", "delete", "req1").returncode == 0
    assert section(workflow_md(home), "requirements") == before[1:]


def test_workflow_add_design_step_with_text_and_prompt(home):
    glia(home, "workflow")
    assert glia(home, "workflow", "add", "des", "Create a UML chart.").returncode == 0
    assert section(workflow_md(home), "design")[-1] == "- Create a UML chart."
    r = glia(home, "workflow", "add", "des", stdin="Draw sequence diagrams\n")
    assert "Add design step" in r.stdout
    assert section(workflow_md(home), "design")[-1] == "- Draw sequence diagrams"


def test_workflow_update_cycles_and_sets_status(home):
    glia(home, "workflow")
    r = glia(home, "workflow", "update", stdin="*\n\n*\n:q\n")
    assert r.returncode == 0
    req = section(workflow_md(home), "requirements")
    assert req[0].startswith("* ") and req[1].startswith("- ") and req[2].startswith("* ")
    glia(home, "workflow", "update", "req1", "-")
    assert section(workflow_md(home), "requirements")[0].startswith("- ")


def test_workflow_completed_prompts_for_archive(home):
    glia(home, "workflow")
    total = sum(1 for l in workflow_md(home).splitlines() if l.startswith("- "))
    r = glia(home, "workflow", "update", stdin="*\n" * total + "y\n")
    assert "Archive this workflow?" in r.stdout
    archive = home / ".glia" / "archive" / f"{datetime.date.today():%Y-%m-%d}-1"
    assert (archive / "workflow.md").is_file()
    assert "- " not in (archive / "workflow.md").read_text()
    assert "* " not in workflow_md(home)  # fresh workflow


def test_workflow_is_configurable_beyond_sdlc(home):
    (home / ".glia").mkdir()
    (home / ".glia" / "workflow.conf").write_text(
        "stage plan pl\nstage do\nstage check chk\nstage act\ntask plan Set objectives\n")
    glia(home, "workflow")
    md = workflow_md(home)
    assert "# plan" in md and "# requirements" not in md
    glia(home, "workflow", "add", "chk", "Measure outcome")
    assert section(workflow_md(home), "check") == ["- Measure outcome"]


# ------------------------------------------------------- repository lists ---
def git(cwd, *args):
    subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@t", *args], cwd=str(cwd),
                   check=True, capture_output=True, text=True)


@pytest.fixture
def origin(tmp_path):
    repo = tmp_path / "origins" / "demo"
    repo.mkdir(parents=True)
    git(repo, "init", "-q")
    (repo / "f.txt").write_text("one\n")
    git(repo, "add", ".")
    git(repo, "commit", "-qm", "one")
    first = subprocess.run(["git", "rev-parse", "HEAD"], cwd=str(repo), capture_output=True,
                           text=True, check=True).stdout.strip()
    (repo / "f.txt").write_text("two\n")
    git(repo, "commit", "-qam", "two")
    return repo, first


def repo_list(home, name="demo", template="assessment"):
    return (home / ".glia" / "workflow" / "repos" / name / f"{template}.md").read_text()


def clone_branch(home, name="demo"):
    return subprocess.run(["git", "symbolic-ref", "--short", "HEAD"], cwd=str(home / "workspace" / name),
                          capture_output=True, text=True, check=True).stdout.strip()


def test_workflow_repo_clones_and_creates_custom_task_list(home, origin):
    # GIVEN a repository URL WHEN the user passes it to workflow --repo
    r = glia(home, "workflow", "--repo", str(origin[0]))
    # THEN it is cloned into the workspace with an assessment list naming it
    assert r.returncode == 0, r.stdout
    assert (home / "workspace" / "demo" / "f.txt").read_text() == "two\n"
    md = repo_list(home)
    assert "# survey" in md and "demo README" in md and "{" not in md
    assert "Progress: 0/" in r.stdout
    assert not clone_branch(home).startswith("glia/")
    assert not (home / ".glia" / "workflow" / "workflow.md").exists()


@pytest.mark.parametrize("form", ["separate", "equals"])
def test_workflow_repo_commit_pins_the_checkout_on_a_new_branch(home, origin, form):
    repo, first = origin
    flags = ["--commit", first] if form == "separate" else [f"--commit={first}"]
    r = glia(home, "workflow", "--repo", str(repo), *flags)
    assert r.returncode == 0, r.stdout
    assert (home / "workspace" / "demo" / "f.txt").read_text() == "one\n"
    assert clone_branch(home) == f"glia/assessment-{first[:12]}"
    assert first[:12] in repo_list(home)


@pytest.mark.parametrize("template,heading,alias_ref", [
    ("assessment", "report", "rep1"),
    ("feature", "development", "dev1"),
    ("testing", "coverage", "cov1"),
    ("merge", "integration", "int1"),
])
def test_workflow_repo_template_creates_a_list_with_its_stages(home, origin, template, heading, alias_ref):
    assert glia(home, "workflow", "--repo", str(origin[0]), "--template", template).returncode == 0
    assert f"# {heading}" in repo_list(home, template=template)
    assert glia(home, "workflow", "--repo", "demo", "update", alias_ref, "*").returncode == 0
    assert section(repo_list(home, template=template), heading)[0].startswith("* ")


def test_workflow_repo_keeps_a_list_per_template(home, origin):
    repo = str(origin[0])
    glia(home, "workflow", "--repo", repo, "--template", "feature")
    glia(home, "workflow", "--repo", repo, "--template", "merge")
    r = glia(home, "workflow", "--repo", "demo")
    assert r.returncode == 0 and "feature" in r.stdout and "merge" in r.stdout
    assert glia(home, "workflow", "--repo", "demo", "update", "dev1").returncode != 0
    assert glia(home, "workflow", "--repo", "demo", "--template", "feature", "update", "dev1", "*").returncode == 0
    assert section(repo_list(home, template="feature"), "development")[0].startswith("* ")


def test_workflow_custom_template_is_listed_and_used(home, origin):
    templates = home / ".glia" / "templates"
    templates.mkdir(parents=True)
    (templates / "audit.conf").write_text("stage plan pl\ntask plan Plan {repo} on {branch}\n")
    assert "audit" in glia(home, "workflow", "templates").stdout
    assert glia(home, "workflow", "--repo", str(origin[0]), "--template", "audit").returncode == 0
    assert section(repo_list(home, template="audit"), "plan")[0].startswith("- Plan demo on ")


def test_workflow_repo_failures_exit_non_zero(home, origin):
    assert glia(home, "workflow", "--repo", str(home / "absent")).returncode != 0
    assert glia(home, "workflow", "--commit", "abc").returncode != 0
    assert glia(home, "workflow", "--template", "feature").returncode != 0
    assert glia(home, "workflow", "--repo").returncode != 0
    assert glia(home, "workflow", "--repo", str(origin[0]), "--template", "nope").returncode != 0
    assert not (home / "workspace").exists()


# -------------------------------------------------------------- bootstrap ---
def bootstrap(home, *args):
    env = dict(os.environ, HOME=str(home), GLIA_HOME=str(home / ".glia"), GLIA_BIN=GLIA)
    return subprocess.run(["bash", str(REPO_ROOT / "scripts" / "bootstrap.sh"), *args], stdin=subprocess.DEVNULL,
                          capture_output=True, text=True, cwd=str(home), env=env, timeout=60)


def test_bootstrap_has_no_default_repositories(home):
    r = bootstrap(home)
    assert r.returncode == 2
    assert "No repositories given" in r.stderr
    assert not (home / "workspace").exists()


def test_bootstrap_sets_up_each_repository_through_workflow(home, origin, tmp_path):
    repo, first = origin
    other = tmp_path / "origins" / "other"
    shutil.copytree(repo, other)
    r = bootstrap(home, "--repo", str(repo), "--commit", first, "--template", "feature", "--repo", str(other))
    assert r.returncode == 0, r.stdout
    assert (home / "workspace" / "demo" / "f.txt").read_text() == "one\n"
    assert clone_branch(home) == f"glia/feature-{first[:12]}"
    assert first[:12] in repo_list(home, template="feature")
    assert (home / "workspace" / "other" / "f.txt").read_text() == "two\n"
    assert "other README" in repo_list(home, "other")


def test_bootstrap_rerun_succeeds_with_several_lists(home, origin):
    repo = str(origin[0])
    assert bootstrap(home, "--repo", repo, "--template", "feature").returncode == 0
    assert bootstrap(home, "--repo", repo, "--template", "merge").returncode == 0
    assert bootstrap(home, "--repo", repo).returncode == 0


def test_bootstrap_continues_past_a_failure_and_reports_it(home, origin):
    r = bootstrap(home, "--repo", str(home / "absent"), "--repo", str(origin[0]))
    assert r.returncode == 1
    assert "Failed: 1" in r.stdout and "Ready:  1" in r.stdout
    assert (home / "workspace" / "demo").is_dir()


def test_bootstrap_rejects_options_without_repo(home):
    assert bootstrap(home, "--commit", "abc").returncode == 2
    assert bootstrap(home, "--template", "merge").returncode == 2


# ------------------------------------------------- repository edge cases ---
def test_workflow_repo_refuses_a_clone_with_a_different_origin(home, origin, tmp_path):
    glia(home, "workflow", "--repo", str(origin[0]))
    other = tmp_path / "elsewhere" / "demo"
    shutil.copytree(origin[0], other)
    r = glia(home, "workflow", "--repo", str(other))
    assert r.returncode != 0
    assert "different origin" in r.stdout


def test_workflow_repo_bare_name_needs_an_existing_clone(home):
    r = glia(home, "workflow", "--repo", "absent")
    assert r.returncode != 0
    assert "No clone named absent" in r.stdout


def test_workflow_repo_refuses_a_directory_that_is_not_a_repository(home, origin):
    (home / "workspace" / "demo").mkdir(parents=True)
    (home / "workspace" / "demo" / "keep.txt").write_text("keep\n")
    r = glia(home, "workflow", "--repo", str(origin[0]))
    assert r.returncode != 0
    assert "not a git repository" in r.stdout
    assert (home / "workspace" / "demo" / "keep.txt").read_text() == "keep\n"


def test_workflow_repo_origin_may_differ_by_suffix(home, origin):
    glia(home, "workflow", "--repo", str(origin[0]))
    assert glia(home, "workflow", "--repo", str(origin[0]) + "/").returncode == 0


def test_workflow_repo_fetches_a_commit_the_clone_lacks(home, origin):
    repo, _ = origin
    glia(home, "workflow", "--repo", str(repo))
    (repo / "f.txt").write_text("three\n")
    git(repo, "commit", "-qam", "three")
    newest = subprocess.run(["git", "rev-parse", "HEAD"], cwd=str(repo), capture_output=True, text=True).stdout.strip()
    assert glia(home, "workflow", "--repo", "demo", "--commit", newest).returncode == 0
    assert (home / "workspace" / "demo" / "f.txt").read_text() == "three\n"
    assert clone_branch(home) == f"glia/assessment-{newest[:12]}"


def test_workflow_repo_unknown_commit_fails_and_leaves_no_list(home, origin):
    r = glia(home, "workflow", "--repo", str(origin[0]), "--commit", "0" * 40)
    assert r.returncode != 0
    assert "not found" in r.stdout
    assert not (home / ".glia" / "workflow" / "repos" / "demo").exists()


def test_workflow_repo_commit_returns_to_its_existing_branch(home, origin):
    repo, first = origin
    glia(home, "workflow", "--repo", str(repo), "--commit", first)
    git(home / "workspace" / "demo", "checkout", "-q", "--detach")
    assert glia(home, "workflow", "--repo", "demo", "--commit", first).returncode == 0
    assert clone_branch(home) == f"glia/assessment-{first[:12]}"


def test_workflow_repo_checkout_conflict_is_reported(home, origin):
    repo, first = origin
    glia(home, "workflow", "--repo", str(repo))
    (home / "workspace" / "demo" / "f.txt").write_text("uncommitted\n")
    r = glia(home, "workflow", "--repo", "demo", "--commit", first)
    assert r.returncode != 0
    assert "Failed to check out" in r.stdout
    assert (home / "workspace" / "demo" / "f.txt").read_text() == "uncommitted\n"


def test_workflow_repo_name_must_be_usable(home):
    assert glia(home, "workflow", "--repo", "https://host/org/..").returncode == 1
    assert glia(home, "workflow", "--repo", "demo", "--template", "../../etc").returncode == 1


def test_workflow_repo_template_flags_need_values(home, origin):
    assert glia(home, "workflow", "--repo", str(origin[0]), "--commit").returncode == 1
    assert glia(home, "workflow", "--repo", str(origin[0]), "--template").returncode == 1


def test_workflow_custom_template_without_stages_is_reported(home, origin):
    templates = home / ".glia" / "templates"
    templates.mkdir(parents=True)
    (templates / "broken.conf").write_text("task plan Orphan\n")
    assert "defines no stages" in glia(home, "workflow", "templates").stdout
    assert glia(home, "workflow", "--repo", str(origin[0]), "--template", "broken").returncode == 1


def test_workflow_several_lists_refuse_a_commit_without_template(home, origin):
    repo, first = origin
    glia(home, "workflow", "--repo", str(repo), "--template", "feature")
    glia(home, "workflow", "--repo", str(repo), "--template", "merge")
    r = glia(home, "workflow", "--repo", "demo", "--commit", first)
    assert r.returncode == 1
    assert "Lists: feature merge" in r.stdout


# --------------------------------------------------------- workflow actions ---
def test_workflow_uses_stages_from_rules_xml(home):
    (home / ".glia").mkdir()
    (home / ".glia" / "rules.xml").write_text(
        '<glia_rules><command name="workflow" description="d" type="internal" target="WorkflowCommand">'
        '<list name="stages"><item>plan|pl</item><item>do</item><item>empty|</item></list>'
        '<list name="template"><item>plan|Write the plan</item><item>not a task</item></list>'
        '</command></glia_rules>')
    assert glia(home, "workflow").returncode == 0
    md = workflow_md(home)
    assert "# plan" in md and "# do" in md and "- Write the plan" in md
    assert "requirements" not in md
    assert glia(home, "workflow", "update", "pl1", "*").returncode == 0


def test_workflow_conf_template_only_changes_tasks(home):
    (home / ".glia").mkdir()
    (home / ".glia" / "workflow.conf").write_text("# tasks only\n\ntask design Only this\nstage\nignored line here\n")
    glia(home, "workflow")
    assert section(workflow_md(home), "design") == ["- Only this"]
    assert section(workflow_md(home), "requirements")


def test_workflow_help_and_templates_create_nothing(home):
    assert "Repository task lists" in glia(home, "workflow", "help").stdout
    assert "merge" in glia(home, "workflow", "templates").stdout
    assert not (home / ".glia" / "workflow").exists()


def test_workflow_archive_now_resets_the_list(home):
    glia(home, "workflow", "add", "dev", "Archive me")
    r = glia(home, "workflow", "archive")
    assert r.returncode == 0
    archive = home / ".glia" / "archive" / f"{datetime.date.today():%Y-%m-%d}-1"
    assert "Archive me" in (archive / "workflow.md").read_text()
    assert "Archive me" not in workflow_md(home)


def test_workflow_archive_prompt_can_be_declined(home):
    glia(home, "workflow")
    total = sum(1 for l in workflow_md(home).splitlines() if l.startswith("- "))
    r = glia(home, "workflow", "update", stdin="*\n" * total + "n\n")
    assert "Workflow kept." in r.stdout
    r = glia(home, "workflow", stdin="n\n")
    assert "Archive this workflow?" in r.stdout


def test_workflow_reference_errors(home):
    glia(home, "workflow")
    for args in (("edit", "nope1", "x"), ("edit", "dev", "x"), ("edit", "dev99", "x"), ("delete",),
                 ("update", "dev0", "*"), ("add", "nope", "x"), ("update", "dev1", "maybe"), ("bogus",)):
        assert glia(home, "workflow", *args).returncode == 1, args


def test_workflow_references_accept_prefixes_and_reject_ambiguity(home):
    (home / ".glia").mkdir()
    (home / ".glia" / "workflow.conf").write_text("stage alpha a1x\nstage alpine a2x\ntask alpha One\ntask alpine Two\n")
    glia(home, "workflow")
    assert glia(home, "workflow", "update", "alph1", "*").returncode == 0
    assert section(workflow_md(home), "alpha") == ["* One"]
    assert glia(home, "workflow", "update", "al1", "*").returncode == 1


def test_workflow_edit_prompts_for_one_task(home):
    glia(home, "workflow")
    r = glia(home, "workflow", "edit", "dev1", stdin="Typed text\n")
    assert r.returncode == 0
    assert section(workflow_md(home), "development")[0] == "- Typed text"
    before = workflow_md(home)
    assert "No changes" in glia(home, "workflow", "edit", "dev1", stdin="\n").stdout
    assert "No changes" in glia(home, "workflow", "edit", "dev1").stdout
    assert workflow_md(home) == before


def test_workflow_interactive_edit_can_go_back(home):
    glia(home, "workflow")
    r = glia(home, "workflow", "edit", stdin=":b\n\n:b\nChanged\n:q\n")
    assert r.returncode == 0
    assert section(workflow_md(home), "requirements")[0] == "- Changed"


def test_workflow_with_no_tasks(home):
    (home / ".glia").mkdir()
    (home / ".glia" / "workflow.conf").write_text("stage empty\n")
    assert "no tasks" in glia(home, "workflow", "edit").stdout


def test_workflow_interactive_update_handles_every_answer(home):
    glia(home, "workflow")
    r = glia(home, "workflow", "update", stdin="*\n:b\n-\nbad\nx\nX\n-\n:q\n")
    assert r.returncode == 0
    assert "Please enter * or -" in r.stdout
    req = section(workflow_md(home), "requirements")
    assert req[0].startswith("- ") and req[1].startswith("* ")


def test_workflow_update_toggles_and_accepts_words(home):
    glia(home, "workflow")
    glia(home, "workflow", "update", "dev1")
    assert section(workflow_md(home), "development")[0].startswith("* ")
    glia(home, "workflow", "update", "dev1", "todo")
    assert section(workflow_md(home), "development")[0].startswith("- ")
    glia(home, "workflow", "update", "dev1", "done")
    assert section(workflow_md(home), "development")[0].startswith("* ")


def test_workflow_add_inserts_at_a_position_and_needs_text(home):
    glia(home, "workflow")
    glia(home, "workflow", "add", "des1", "First now")
    assert section(workflow_md(home), "design")[0] == "- First now"
    assert glia(home, "workflow", "add", "des", stdin="").returncode == 1


def test_workflow_file_tolerates_hand_edits(home):
    glia(home, "workflow")
    path = home / ".glia" / "workflow" / "workflow.md"
    path.write_text("- Orphan task\nnot a task line\n\n# Custom Stage\n\u00d7 Done with a times sign\n* Done\n")
    r = glia(home, "workflow", stdin="n\n")
    assert "custom stage1" in r.stdout
    assert "general1" in r.stdout


def test_workflow_unwritable_home_is_an_error(home):
    (home / ".glia").write_text("a file, not a directory")
    assert glia(home, "workflow").returncode == 3


def test_home_defaults_to_dot_glia_under_home(home):
    env = {k: v for k, v in env_for(home).items() if k != "GLIA_HOME"}
    assert glia(home, "workflow", env=env).returncode == 0
    assert (home / ".glia" / "workflow" / "workflow.md").is_file()
    env = {k: v for k, v in env.items() if k != "HOME"}
    assert glia(home, "taskbox", "list", env=env).returncode == 0


# ---------------------------------------------------------------- taskbox ---
@pytest.fixture
def two_files(home):
    (home / "1").mkdir()
    (home / "2").mkdir()
    (home / "1" / "out.txt").write_text("alpha\nkeyword one\nbeta\n" + "pad\n" * 15)
    (home / "2" / "out.txt").write_text("alpha\ngamma\nbeta\n")
    glia(home, "taskbox", "store", "*1", "~/1/out.txt")
    glia(home, "taskbox", "store", "*2", "~/2/out.txt")
    return home


def test_taskbox_store_writes_env_file(two_files):
    env = (two_files / ".glia" / "workflow" / "taskbox.env").read_text()
    assert '*1 "~/1/out.txt"' in env and '*2 "~/2/out.txt"' in env


def test_taskbox_compare_uses_default_wildcards(two_files):
    r = glia(two_files, "taskbox", "compare")
    assert r.returncode == 0
    assert "keyword one" in r.stdout and "gamma" in r.stdout


def test_taskbox_search_displays_both_sides_with_zero_results(two_files):
    r = glia(two_files, "taskbox", "search", "keyword")
    lines = r.stdout.splitlines()
    assert "1/out.txt" in lines[0] and "2/out.txt" in lines[0]
    assert lines[0].index(" | ") == (100 - 3) // 2
    assert lines[1].startswith("1 result") and "0 results" in lines[1]
    assert any("2: keyword one" in l for l in lines)


def test_taskbox_context_shows_ten_lines_around_match(two_files):
    r = glia(two_files, "taskbox", "context", "keyword")
    assert "1- alpha" in r.stdout
    assert "12- pad" in r.stdout
    assert "13- pad" not in r.stdout


# ----------------------------------------------------------------- review ---
def test_review_searches_terms_in_default_wildcard(two_files):
    env = two_files / ".glia" / "workflow" / "taskbox.env"
    env.write_text(env.read_text() + 'review "alpha" "keyword" "absent"\n')
    r = glia(two_files, "review")
    assert r.returncode == 0
    assert '"alpha": 1 result' in r.stdout
    assert '"keyword": 1 result' in r.stdout
    assert '"absent": 0 results' in r.stdout
    r2 = glia(two_files, "review", str(two_files / "2" / "out.txt"))
    assert '"keyword": 0 results' in r2.stdout


def test_taskbox_usage_errors(home):
    assert glia(home, "taskbox", "store", "*1").returncode == 1
    assert glia(home, "taskbox", "search").returncode == 1
    assert glia(home, "taskbox", "bogus").returncode == 1


def test_taskbox_list_and_env_forms(two_files):
    r = glia(two_files, "taskbox")
    assert '*1 "~/1/out.txt"' in r.stdout
    env = two_files / ".glia" / "workflow" / "taskbox.env"
    env.write_text('# comment\n\n*3="~/1/out.txt"\nplain unquoted\n')
    r = glia(two_files, "taskbox", "search", "keyword", "*3", "*3")
    assert r.stdout.count("1 result") >= 2
    assert "plain" in glia(two_files, "taskbox", "list").stdout


def test_taskbox_list_with_no_entries(home):
    assert "(no entries)" in glia(home, "taskbox", "list").stdout


def test_taskbox_compare_failures_and_identical_files(two_files):
    assert glia(two_files, "taskbox", "compare", "*1", "*missing").returncode == 3
    assert glia(two_files, "taskbox", "compare", "*missing", "*2").returncode == 3
    assert "No differences." in glia(two_files, "taskbox", "compare", "*1", "*1").stdout


def test_taskbox_compare_directories(home):
    for side, files in (("a", {"same.txt": "s", "only_a.txt": "a", "diff.txt": "1"}),
                        ("b", {"same.txt": "s", "only_b.txt": "b", "diff.txt": "2"})):
        (home / side).mkdir()
        for name, text in files.items():
            (home / side / name).write_text(text + "\n")
    r = glia(home, "taskbox", "compare", str(home / "a"), str(home / "b"))
    assert r.returncode == 0
    assert "only_a.txt" in r.stdout and "only_b.txt" in r.stdout
    assert "Files differ: diff.txt" in r.stdout
    assert "same.txt" not in r.stdout


def test_taskbox_compare_file_with_directory(home):
    (home / "dir").mkdir()
    (home / "file.txt").write_text("x\n")
    assert "Cannot compare" in glia(home, "taskbox", "compare", str(home / "dir"), str(home / "file.txt")).stdout


def test_taskbox_compare_large_files_uses_positional_diff(home):
    (home / "a.txt").write_text("".join(f"line {i}\n" for i in range(7000)))
    (home / "b.txt").write_text("".join(f"line {i if i != 3 else 'x'}\n" for i in range(7000)))
    r = glia(home, "taskbox", "compare", str(home / "a.txt"), str(home / "b.txt"))
    assert r.returncode == 0
    assert "line 3" in r.stdout and "line x" in r.stdout


def test_taskbox_search_directories_and_context_overlap(home):
    (home / "d" / "sub").mkdir(parents=True)
    (home / "d" / "one.txt").write_text("hit\nhit\n" + "pad\n" * 30 + "hit\n")
    (home / "d" / "sub" / "two.txt").write_text("hit\n")
    (home / "d" / "bin.dat").write_bytes(b"hit\0\n")
    (home / "d" / ".git").mkdir()
    (home / "d" / ".git" / "config").write_text("hit\n")
    d = str(home / "d")
    r = glia(home, "taskbox", "search", "hit", d, "*absent")
    assert "4 results" in r.stdout
    assert "(not set)" in r.stdout
    assert "config" not in r.stdout
    r = glia(home, "taskbox", "context", "hit", d, d)
    assert "--" in r.stdout


def test_taskbox_search_with_a_missing_stored_path_and_long_lines(home):
    glia(home, "taskbox", "store", "*1", str(home / "gone.txt"))
    long_name = home / ("x" * 80 + ".txt")
    long_name.write_text("hit \t" + "\u00e9" * 80 + "\n")
    r = glia(home, "taskbox", "search", "hit", "*1", str(long_name))
    assert "(missing)" in r.stdout
    assert "..." in r.stdout


def test_taskbox_context_uses_the_rules_setting(home):
    (home / ".glia").mkdir()
    (home / ".glia" / "rules.xml").write_text(
        '<glia_rules><command name="taskbox" description="d" type="internal" target="TaskboxCommand">'
        '<param key="context_lines" value="1"/></command></glia_rules>')
    (home / "f.txt").write_text("a\nb\nhit\nc\nd\n")
    r = glia(home, "taskbox", "context", "hit", str(home / "f.txt"), str(home / "f.txt"))
    assert "2- b" in r.stdout and "1- a" not in r.stdout


# ----------------------------------------------------------- review errors ---
def test_review_store_add_and_errors(two_files):
    assert glia(two_files, "review").returncode == 1
    assert glia(two_files, "review", "store").returncode == 1
    assert glia(two_files, "review", "store", "alpha").returncode == 0
    assert glia(two_files, "review", "add", "beta").returncode == 0
    r = glia(two_files, "review")
    assert '"alpha": 1 result' in r.stdout and '"beta": 1 result' in r.stdout
    assert glia(two_files, "review", str(two_files / "absent.txt")).returncode == 3


def test_review_needs_the_default_wildcard(home):
    glia(home, "review", "store", "term")
    assert glia(home, "review").returncode == 1


def test_clean_with_nothing_to_archive(home):
    assert "nothing to archive" in glia(home, "clean").stdout


# ------------------------------------------------------------------ clean ---
def test_clean_archives_and_resets_workflow(two_files):
    glia(two_files, "workflow", "add", "dev", "Unique marker step")
    r = glia(two_files, "clean")
    assert r.returncode == 0
    archive = two_files / ".glia" / "archive" / f"{datetime.date.today():%Y-%m-%d}-1"
    assert "Unique marker step" in (archive / "workflow.md").read_text()
    assert (archive / "taskbox.env").is_file()
    assert not (two_files / ".glia" / "workflow" / "taskbox.env").exists()
    assert "Unique marker step" not in workflow_md(two_files)
