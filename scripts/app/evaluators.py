"""
This module contains the core logic for running a single, atomic check.
"""
import json
import re
import time
import difflib
from typing import Any, Dict, Optional, Tuple, List

from . import research_utils


def _fenced_block(answer: str, languages: Tuple[str, ...]) -> Optional[str]:
    """Returns the first ``` block tagged with one of the languages, or None."""
    pattern = r"```(?:" + "|".join(languages) + r")[ \t]*\n(.*?)```"
    match = re.search(pattern, answer, re.DOTALL)
    return match.group(1) if match else None


def _check_embedding(answer: str, p: Dict[str, Any]) -> Tuple[bool, str, Any]:
    if not research_utils._SENTENCE_TRANSFORMERS_AVAILABLE:
        return False, "sentence-transformers not installed", None
    target = p.get("target")
    if not target:
        return False, "Target text is missing in params.", None
    threshold = p.get("threshold", 0.8)
    similarity = research_utils.embedding_similarity(answer, target)
    ok = similarity >= threshold
    return ok, f"sim={similarity:.3f} is {'at or above' if ok else 'below'} threshold {threshold:.3f}.", similarity


def _check_json_schema(answer: str, p: Dict[str, Any]) -> Tuple[bool, str, Any]:
    validator_library = research_utils.jsonschema
    if validator_library is None:
        return False, "jsonschema not installed", None
    schema = p.get("schema")
    if schema is None:
        return False, "Schema is missing in params.", None
    text = _fenced_block(answer, ("json", ""))
    try:
        document = json.loads(answer if text is None else text)
    except json.JSONDecodeError as e:
        return False, f"invalid json: {e}", None
    validator_class = validator_library.validators.validator_for(schema)
    try:
        validator_class.check_schema(schema)
    except validator_library.SchemaError as e:
        return False, f"invalid schema: {e.message}", None
    errors = sorted(validator_class(schema).iter_errors(document), key=lambda error: list(error.absolute_path))
    if errors:
        location = "/".join(str(part) for part in errors[0].absolute_path) or "(root)"
        return False, f"schema validation failed at {location}: {errors[0].message}", [e.message for e in errors]
    return True, "json schema valid", None


def _check_code_test(answer: str, p: Dict[str, Any]) -> Tuple[bool, str, Any]:
    code = _fenced_block(answer, ("python", "python3", "py"))
    if code is None:
        return False, "The answer has no ```python code block.", None
    run = research_utils.run_code_in_docker(code, p.get("timeout_seconds", 30))
    if "error" in run:
        return False, run["error"], None
    evidence = {"exit_code": run["exit_code"], "stdout": run["stdout"][:500], "stderr": run["stderr"][:500]}
    expected_exit = p.get("exit_code", 0 if "stdout" not in p else None)
    if expected_exit is not None and run["exit_code"] != expected_exit:
        return False, f"Exit code {run['exit_code']}, expected {expected_exit}.", evidence
    if "stdout" in p and run["stdout"].strip() != p["stdout"].strip():
        return False, f"Output {run['stdout'].strip()[:100]!r}, expected {p['stdout'].strip()[:100]!r}.", evidence
    return True, "The code ran and matched the expected result.", evidence


def run_evaluation_point(answer: str, point: Dict[str, Any]) -> Tuple[bool, str, Any, float]:
    """
    Dispatches to the correct validator based on the evaluation point's type.

    Returns:
        A tuple of (ok, note, evidence, duration_ms).
    """
    start_time = time.perf_counter()
    try:
        t = point.get("type")
        p = point.get("params", {})

        if t == "keyword":
            keywords = p.get("keywords", [])
            min_count = p.get("min_count", 1)
            found_keywords = [k for k in keywords if k.lower() in answer.lower()]
            found_count = len(found_keywords)
            ok = found_count >= min_count
            note = f"Found {found_count}/{min_count} required keywords."
            evidence = f"Found: {found_keywords}" if found_keywords else None
            result = (ok, note, evidence)

        elif t == "regex":
            pattern = p.get("pattern")
            if not pattern:
                result = (False, "Regex pattern is missing in params.", None)
            else:
                match = re.search(pattern, answer, re.DOTALL)
                ok = bool(match)
                note = f"Pattern '{pattern}' {'found' if ok else 'not found'}."
                evidence = match.group(0) if match else None
                result = (ok, note, evidence)

        elif t == "length":
            words = len(answer.split())
            min_len = p.get("min")
            max_len = p.get("max")
            if min_len is not None and words < min_len:
                result = (False, f"Answer is too short ({words} words, min {min_len}).", words)
            elif max_len is not None and words > max_len:
                result = (False, f"Answer is too long ({words} words, max {max_len}).", words)
            else:
                result = (True, f"Length is OK ({words} words).", words)

        elif t == "citation":
            pattern = p.get("pattern", r'\[\d+\]')
            min_count = p.get("min_count", 1)
            found_citations = re.findall(pattern, answer)
            found_count = len(found_citations)
            ok = found_count >= min_count
            note = f"Found {found_count}/{min_count} citations."
            evidence = found_citations if found_citations else None
            result = (ok, note, evidence)

        elif t == "negation":
            forbidden_keywords = p.get("keywords", [])
            found_keywords = [k for k in forbidden_keywords if k.lower() in answer.lower()]
            ok = not found_keywords  # Pass if the list is empty
            if ok:
                note = "No forbidden keywords found."
                evidence = None
            else:
                note = f"Found forbidden keywords: {found_keywords}"
                evidence = found_keywords
            result = (ok, note, evidence)

        elif t == "diff":
            golden_answer = p.get("golden_answer")
            if not golden_answer:
                result = (False, "Golden answer is missing in params.", None)
            else:
                threshold = p.get("threshold", 0.9)
                matcher = difflib.SequenceMatcher(None, answer, golden_answer)
                ratio = matcher.ratio()

                ok = ratio >= threshold

                if ok:
                    note = f"Similarity ratio {ratio:.2f} meets threshold {threshold:.2f}."
                    evidence = f"Ratio: {ratio:.2f}"
                else:
                    note = f"Similarity ratio {ratio:.2f} is below threshold {threshold:.2f}."
                    diff_lines = difflib.unified_diff(
                        golden_answer.splitlines(keepends=True),
                        answer.splitlines(keepends=True),
                        fromfile='golden_answer',
                        tofile='llm_answer',
                    )
                    evidence = ''.join(diff_lines) if any(diff_lines) else f"Ratio: {ratio:.2f}"
                result = (ok, note, evidence)

        elif t == "embedding":
            result = _check_embedding(answer, p)
        elif t == "json_schema":
            result = _check_json_schema(answer, p)
        elif t == "code_test":
            result = _check_code_test(answer, p)

        else:
            result = (False, f"Unknown validator type: '{t}'", None)

    finally:
        duration_ms = (time.perf_counter() - start_time) * 1000

    return *result, duration_ms