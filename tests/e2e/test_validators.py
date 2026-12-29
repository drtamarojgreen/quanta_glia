"""Tests for the embedding, json_schema and code_test evaluation points."""
import os
import stat
import sys
import tempfile
import types
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..')))

from scripts.app import evaluators, research_utils

# Runs the code with the local interpreter, so these tests need no Docker. They show what
# the validator does with a result, and which flags it asks for, not that the real
# container isolates anything.
FAKE_DOCKER = """#!/bin/sh
echo "$@" >> "$FAKE_DOCKER_LOG"
case "$1" in
    rm) exit 0 ;;
    run)
        if [ -n "$FAKE_DOCKER_FAILS" ]; then echo "daemon not running" >&2; exit 125; fi
        exec "$REAL_PYTHON" -I -
        ;;
esac
"""


def check(answer, point_type, **params):
    return evaluators.run_evaluation_point(answer, {"type": point_type, "params": params})


class TestCodeTest(unittest.TestCase):

    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.dir.cleanup)
        root = Path(self.dir.name)
        docker = root / "docker"
        docker.write_text(FAKE_DOCKER)
        docker.chmod(docker.stat().st_mode | stat.S_IEXEC)
        self.log = root / "docker.log"
        self.marker = root / "ran"
        env = {"PATH": f"{root}{os.pathsep}{os.environ['PATH']}", "FAKE_DOCKER_LOG": str(self.log),
               "REAL_PYTHON": sys.executable}
        patcher = patch.dict(os.environ, env)
        patcher.start()
        self.addCleanup(patcher.stop)

    def test_matching_output_passes(self):
        ok, note, evidence, _ = check("Sure:\n```python\nprint('Hello, World!')\n```", "code_test", stdout="Hello, World!")
        self.assertTrue(ok, note)
        self.assertEqual(evidence["exit_code"], 0)

    def test_different_output_fails(self):
        ok, note, _, _ = check("```python\nprint('Hello World')\n```", "code_test", stdout="Hello, World!")
        self.assertFalse(ok)
        self.assertIn("expected", note)

    def test_failing_code_fails_with_its_exit_code(self):
        ok, note, evidence, _ = check("```python\nprint(hello)\n```", "code_test", exit_code=0)
        self.assertFalse(ok)
        self.assertEqual(note, "Exit code 1, expected 0.")
        self.assertIn("NameError", evidence["stderr"])

    def test_expected_failure_can_pass(self):
        ok, _, _, _ = check("```python\nimport sys\nsys.exit(3)\n```", "code_test", exit_code=3)
        self.assertTrue(ok)

    def test_exit_code_defaults_to_zero_with_no_expectations(self):
        self.assertTrue(check("```python\npass\n```", "code_test")[0])
        self.assertFalse(check("```python\nraise SystemExit(2)\n```", "code_test")[0])

    def test_answer_without_a_python_block_is_not_run(self):
        ok, note, _, _ = check(f"open('{self.marker}', 'w')", "code_test")
        self.assertFalse(ok)
        self.assertIn("no ```python code block", note)
        self.assertFalse(self.log.exists())

    def test_without_docker_the_code_never_runs_on_this_machine(self):
        code = f"```python\nopen('{self.marker}', 'w')\n```"
        with patch.object(research_utils.shutil, "which", return_value=None), \
             patch.object(research_utils.subprocess, "run", side_effect=AssertionError("must not run anything")):
            ok, note, _, _ = check(code, "code_test")
        self.assertFalse(ok)
        self.assertIn("Docker is not available", note)
        self.assertFalse(self.marker.exists())

    def test_container_is_locked_down(self):
        check("```python\npass\n```", "code_test")
        run = next(line for line in self.log.read_text().splitlines() if line.startswith("run"))
        for flags in ("--network none", "--read-only", "--cap-drop ALL", "--security-opt no-new-privileges",
                      "--memory 256m", "--memory-swap 256m", "--pids-limit 64", "--user 65534:65534", "--rm"):
            self.assertIn(flags, run)
        self.assertNotIn("-v ", run)
        self.assertNotIn("--privileged", run)

    def test_point_cannot_choose_the_image_or_flags(self):
        check("```python\npass\n```", "code_test", image="evil:latest", network="host")
        log = self.log.read_text()
        self.assertNotIn("evil", log)
        self.assertNotIn("--network host", log)

    def test_code_travels_on_stdin_not_the_command_line(self):
        check("```python\nprint('secret-marker')\n```", "code_test")
        self.assertNotIn("secret-marker", self.log.read_text())

    def test_timeout_fails_and_removes_the_container(self):
        ok, note, _, _ = check("```python\nimport time\ntime.sleep(30)\n```", "code_test", timeout_seconds=1)
        self.assertFalse(ok)
        self.assertIn("did not finish within 1 seconds", note)
        name = self.log.read_text().split("--name ")[1].split()[0]
        self.assertIn(f"rm -f {name}", self.log.read_text())

    def test_timeout_cannot_exceed_the_maximum(self):
        with patch.object(research_utils.subprocess, "run", wraps=research_utils.subprocess.run) as run:
            check("```python\npass\n```", "code_test", timeout_seconds=99999)
        self.assertEqual(run.call_args_list[0].kwargs["timeout"], research_utils.CODE_TEST_MAX_SECONDS)

    def test_endless_output_is_cut_off(self):
        with patch.object(research_utils, "CODE_TEST_MAX_OUTPUT_BYTES", 10_000):
            ok, note, _, _ = check("```python\nwhile True:\n    print('x' * 1000)\n```", "code_test", timeout_seconds=20)
        self.assertFalse(ok)
        self.assertIn("bytes of output", note)

    def test_docker_failure_is_not_reported_as_the_code_failing(self):
        with patch.dict(os.environ, {"FAKE_DOCKER_FAILS": "1"}):
            ok, note, _, _ = check("```python\npass\n```", "code_test")
        self.assertFalse(ok)
        self.assertIn("Docker could not run the code: daemon not running", note)


class TestJsonSchema(unittest.TestCase):
    SCHEMA = {"type": "object", "properties": {"id": {"type": "number"}, "tags": {"type": "array", "items": {"type": "string"}}},
              "required": ["id"]}

    def test_valid_document(self):
        self.assertEqual(check('{"id": 1}', "json_schema", schema=self.SCHEMA)[:2], (True, "json schema valid"))

    def test_fenced_document(self):
        for fence in ("```json\n", "```\n"):
            self.assertTrue(check(f'Here:\n{fence}{{"id": 1}}\n```', "json_schema", schema=self.SCHEMA)[0])

    def test_invalid_json(self):
        ok, note, _, _ = check("{'id': 1}", "json_schema", schema=self.SCHEMA)
        self.assertFalse(ok)
        self.assertIn("invalid json", note)

    def test_failure_names_the_location_and_every_error(self):
        ok, note, evidence, _ = check('{"tags": [1]}', "json_schema", schema=self.SCHEMA)
        self.assertFalse(ok)
        self.assertIn("schema validation failed", note)
        self.assertEqual(len(evidence), 2)
        ok, note, _, _ = check('{"id": 1, "tags": [1]}', "json_schema", schema=self.SCHEMA)
        self.assertIn("at tags/0", note)

    def test_keywords_beyond_type_and_required_are_enforced(self):
        schema = {"type": "string", "pattern": "^a", "minLength": 2}
        self.assertTrue(check('"ab"', "json_schema", schema=schema)[0])
        self.assertFalse(check('"a"', "json_schema", schema=schema)[0])
        self.assertFalse(check('"bb"', "json_schema", schema=schema)[0])

    def test_bad_or_missing_schema_is_reported(self):
        self.assertIn("invalid schema", check("{}", "json_schema", schema={"type": "nonsense"})[1])
        self.assertEqual(check("{}", "json_schema")[1], "Schema is missing in params.")


class TestEmbedding(unittest.TestCase):

    def test_similarity_uses_the_model_and_computes_cosine(self):
        class Model:
            created = []

            def __init__(self, name):
                Model.created.append(name)

            def encode(self, texts):
                return [[1.0, 0.0] if t == "same" else [0.0, 1.0] if t == "other" else [1.0, 1.0] for t in texts]

        fake = types.ModuleType("sentence_transformers")
        fake.SentenceTransformer = Model
        with patch.dict(sys.modules, {"sentence_transformers": fake}), \
             patch.object(research_utils, "_embedding_model", None):
            self.assertAlmostEqual(research_utils.embedding_similarity("same", "same"), 1.0)
            self.assertAlmostEqual(research_utils.embedding_similarity("same", "other"), 0.0)
            self.assertAlmostEqual(research_utils.embedding_similarity("same", "half"), 0.7071, places=3)
        self.assertEqual(Model.created, [research_utils.EMBEDDING_MODEL])   # loaded once

    def test_missing_target_is_reported(self):
        with patch.object(research_utils, "_SENTENCE_TRANSFORMERS_AVAILABLE", True):
            self.assertEqual(check("text", "embedding")[1], "Target text is missing in params.")


if __name__ == '__main__':
    unittest.main()
