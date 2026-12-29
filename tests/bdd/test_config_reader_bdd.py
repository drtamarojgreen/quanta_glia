"""BDD scenarios for the readers of config.yaml: each reads what the file says."""
import importlib
import shutil
import subprocess
import sys
from pathlib import Path

from bdd_support import GLIA, REPO_ROOT, age, env_for, glia, home, needs_glia
import pytest


def script_module(name):
    if str(REPO_ROOT) not in sys.path:
        sys.path.insert(0, str(REPO_ROOT))
    module = importlib.import_module(f"scripts.{name}")
    return module


# ----------------------------------------------------------------- python reader ---
@pytest.mark.parametrize("text,expected", [
    ('main:\n  topics:\n    - "how-to"\n    - multi-agent-plan\n', {"main": {"topics": ["how-to", "multi-agent-plan"]}}),
    ("main:\n  topics:\n  - a-b\n", {"main": {"topics": ["a-b"]}}),
    ("main:\n  topics:\n    - alpha # a note\n    - 'C# notes'\n", {"main": {"topics": ["alpha", "C# notes"]}}),
    ("main:\n  topics: [a, 'b, c', d-e]\n", {"main": {"topics": ["a", "b, c", "d-e"]}}),
    ("topics:\n  - how-to\n", {"topics": ["how-to"]}),
    ("topics:\n- how-to\n", {"topics": ["how-to"]}),
    ("llm:\n  enabled: false\n  cache: True\n", {"llm": {"enabled": False, "cache": True}}),
    ('llm:\n  word: "false"\n', {"llm": {"word": "false"}}),
    ("max_repos: 10\n", {"max_repos": 10}),
    ('url: "http://h:8080/x" # where\n', {"url": "http://h:8080/x"}),
    ("pruning: # the limit\n  age_threshold_days: 3653\n", {"pruning": {"age_threshold_days": 3653}}),
    ("﻿main:\n  key: value\n", {"main": {"key": "value"}}),
    ("main:\r\n  key: value\r\n", {"main": {"key": "value"}}),
    ("main:\n  said: \"say 'hi'\"\n  its: 'it''s'\n", {"main": {"said": "say 'hi'", "its": "it's"}}),
    ('main:\n  digits: "10"\n  empty: ""\n  after: x\n', {"main": {"digits": "10", "empty": "", "after": "x"}}),
    ("pruning:\n  weights:\n    age: 0.2 # part\n  strategy: careful\n", {"pruning": {"weights": {"age": "0.2"}, "strategy": "careful"}}),
    ("pruning:\n  age_threshold_days:3653\n", {"pruning": {"age_threshold_days": 3653}}),  # as glia takes it
    ("main:\n\tkey: value\n", {"main": {"key": "value"}}),
    ("---\nmain:\n  a: 1\nmain:\n  b: 2\n", {"main": {"a": 1, "b": 2}}),
])
def test_the_reader_reads_what_the_file_says(tmp_path, text, expected):
    path = tmp_path / "config.yaml"
    path.write_bytes(text.encode())
    assert script_module("utils").load_config(path) == expected


def test_the_harvester_has_the_same_reader():
    assert script_module("harvester").load_config is script_module("utils").load_config


def test_this_repositorys_file(tmp_path):
    read = script_module("utils").load_config(REPO_ROOT / "config.yaml")
    assert read["llamacpp"]["enabled"] is False
    assert read["max_repos"] == 10 and read["pruning"]["age_threshold_days"] == 3653
    assert read["pruning"]["scoring_weights"]["usage"] == "0.5"


# ---------------------------------------------------------------------- callers ---
@pytest.mark.parametrize("word,enabled", [("false", False), ('"false"', False), ("no", False), ("off", False), ("", False),
                                           ("true", True), ("yes", True)])
def test_the_llm_is_on_only_if_the_file_says_so(tmp_path, monkeypatch, word, enabled):
    config = tmp_path / "config.yaml"
    config.write_text(f"llamacpp:\n  enabled: {word}\n  url: http://127.0.0.1:9/none\n")
    read = script_module("utils").load_config(config)
    research = script_module("app.research_utils")
    monkeypatch.setattr(research, "load_config", lambda path: read)
    assert research.connect_to_llm().enabled is enabled


def run_script(home, name, *args):
    return subprocess.run([sys.executable, "-B", str(REPO_ROOT / "scripts" / name), *args], capture_output=True, text=True,
                          cwd=str(home), env=env_for(home), timeout=30)


def test_the_harvester_is_off_in_this_repository(home):
    shutil.copy(REPO_ROOT / "config.yaml", home)
    r = run_script(home, "harvester.py", "nowhere")
    assert r.returncode == 0 and "disabled in config.yaml" in r.stderr and not (home / "repo_cache").exists()


def test_top_level_settings_count(home):
    (home / "config.yaml").write_text('knowledge_base: "./kept"\ntarget_topics: "how-to,NOTES"\nmax_repos: 1\n')
    for name in ("one", "two"):
        (home / name).mkdir()
        for file in ("how-to.md", "NOTES.txt", "README.md"):
            (home / name / file).write_text("text\n")
    assert run_script(home, "quanta_glia.py", "one", "two").returncode == 0
    assert sorted(found.name for found in (home / "kept" / "one").iterdir()) == ["NOTES.txt", "how-to.md", "repository_analysis.json"]
    assert not (home / "kept" / "two").exists()


def test_the_pruner_takes_top_level_settings_as_glia_does(home):
    (home / "config.yaml").write_text('knowledge_base: "./kept"\nage_threshold_days: 3653\npruning:\n'
                                      "  scoring_weights:\n    usage: 0.5\n    age: 0.2\n"
                                      "  decision_thresholds:\n    archive: 0.7\n")
    young, old = home / "kept" / "young", home / "kept" / "old"
    for path, years in ((young, 5), (old, 11)):
        path.mkdir(parents=True)
        age(path, years)
    assert run_script(home, "pruner.py").returncode == 0
    assert young.exists() and not old.exists()


@pytest.mark.parametrize("cache", [".", "..", "./knowledge_base"])
@pytest.mark.parametrize("name", ["quanta_glia.py", "harvester.py"])
def test_a_cache_that_would_take_the_work_with_it_is_refused(home, cache, name):
    work = home / "work"
    (work / "precious").mkdir(parents=True)
    (work / "knowledge_base" / "entry").mkdir(parents=True)
    (work / "config.yaml").write_text(f'repo_cache: "{cache}"\nllamacpp:\n  enabled: true\n  url: http://127.0.0.1:9/none\n')
    r = run_script(work, name, "precious")
    assert r.returncode != 0 and "repo_cache" in r.stderr
    assert (work / "precious").is_dir() and (work / "knowledge_base" / "entry").is_dir()


# ----------------------------------------------------------------- glia's reader ---
@needs_glia
@pytest.mark.parametrize("text,setting,value", [
    ("﻿age_threshold_days: 3653\n", "age_threshold_days", "3653"),
    ('age_threshold_days: "3653" # ten years\n', "age_threshold_days", "3653"),
    ("age_threshold_days: 3653\t# ten years\n", "age_threshold_days", "3653"),
    ("age_threshold_days: 3653\r\n", "age_threshold_days", "3653"),
    ("pruning:\r  age_threshold_days: 3653\r", "age_threshold_days", "3653"),
    ('"age_threshold_days": 3653\n', "age_threshold_days", "3653"),
    ("knowledge_base: './kept' # where\n", "knowledge_base", "./kept"),
    ("target_topics:\n  - how-to\n  - 'C# notes' # both\nmax_repos: 4\n", "target_topics", "how-to,C# notes"),
    ('search_paths: ["/docs", /src]\n', "search_paths", "/docs,/src"),
    ('target_topics: "README,LICENSE"\n', "target_topics", "README,LICENSE"),
])
def test_glia_reads_what_the_file_says(home, text, setting, value):
    (home / "config.yaml").write_bytes(text.encode())
    assert glia(home, "config", setting).stdout.splitlines()[0] == value


@pytest.mark.parametrize("tool", ["glia", "pruner.py"])
@pytest.mark.parametrize("content", [
    "pruning:\n  age_threshold_days: 3653\n".encode("utf-16"), b"pruning:\n  age_threshold_days 3653\n", None,
])
def test_a_file_that_cannot_be_read_for_the_limit_prunes_nothing(home, tool, content):
    config = home / "config.yaml"
    config.write_bytes(content or b"age_threshold_days: 3653\n")
    if content is None:
        config.chmod(0)
        try:
            config.read_bytes()
            pytest.skip("this user reads everything")
        except PermissionError:
            pass
    kept = home / "knowledge_base" / "stale"
    kept.mkdir(parents=True)
    age(kept, 20)
    r = glia(home, "prune") if tool == "glia" else run_script(home, tool)
    assert r.returncode != 0
    assert kept.is_dir()


@needs_glia
def test_visionlint_takes_the_same_quotes_and_mark(home):
    program = Path(GLIA).with_name("visionlint" + Path(GLIA).suffix)
    if not program.is_file():
        pytest.skip("visionlint isn't built")
    base = home / "visionlint runs"
    (home / "config.yaml").write_text(f'﻿temp_base_dir: "{base}" # where\n')
    (home / "build.log").write_text("fine\n")
    (home / "project").mkdir()
    r = subprocess.run([str(program), "build.log", "project"], capture_output=True, text=True, cwd=str(home),
                       env=env_for(home), timeout=15)
    assert r.returncode == 0 and base.is_dir()
