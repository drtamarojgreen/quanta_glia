"""
Shared utilities for the research framework, including the LLM client.
"""
import importlib.util
import json
import logging
import math
import os
import shutil
import subprocess
import sys
import tempfile
import urllib.request
import uuid
from typing import Dict, List, Optional
from pathlib import Path

# Add project root to the Python path to allow for absolute imports
project_root = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(project_root))
from scripts.utils import is_on, load_config

# Setup logging
logging.basicConfig(level=logging.INFO, format='%(levelname)s: %(message)s')

try:
    import resource
except ImportError:  # not available on Windows
    resource = None

# Optional validator dependencies. An evaluation point that needs a missing one fails and says so.
try:
    import jsonschema
except ImportError:
    jsonschema = None

_SENTENCE_TRANSFORMERS_AVAILABLE = importlib.util.find_spec("sentence_transformers") is not None
EMBEDDING_MODEL = "all-MiniLM-L6-v2"
_embedding_model = None

# Set by whoever runs the evaluation, never by an evaluation point: points can come from files.
CODE_TEST_IMAGE = os.environ.get("GLIA_CODE_TEST_IMAGE", "python:3.12-slim")
CODE_TEST_MAX_SECONDS = 60
CODE_TEST_MAX_OUTPUT_BYTES = 1_000_000

class LLMClient:
    """A client to get answers from a local LLaMA.cpp server."""
    def __init__(self, url: str, enabled: bool):
        self.url = url
        self.enabled = enabled

    def get_completion(self, prompt: str, n_predict: int = 512) -> Optional[str]:
        """Fetches a completion for a given prompt from the LLM. Returns None when it is disabled."""
        if not self.enabled:
            logging.warning("LLaMA.cpp is not enabled, so there is no completion.")
            return None

        logging.info(f"Sending prompt to LLaMA.cpp: '{prompt[:40]}...'")

        data = {
            "prompt": prompt,
            "n_predict": n_predict,
            "temperature": 0.7,
        }

        req = urllib.request.Request(
            self.url,
            data=json.dumps(data).encode('utf-8'),
            headers={'Content-Type': 'application/json'}
        )

        try:
            with urllib.request.urlopen(req) as response:
                if response.status == 200:
                    response_data = json.loads(response.read().decode('utf-8'))
                    content = response_data.get("content", "").strip()
                    logging.info("Successfully received response from LLaMA.cpp.")
                    return content
                else:
                    logging.error(f"LLaMA.cpp server returned status: {response.status}")
                    return f"Error: Failed to get response from LLM (status: {response.status})."
        except Exception as e:
            logging.error(f"Failed to connect to LLaMA.cpp server at {self.url}: {e}")
            return f"Error: Could not connect to LLM: {e}"

    def get_answer(self, topic: str) -> Optional[str]:
        """Convenience method for getting a standard answer for a topic."""
        return self.get_completion(prompt=topic, n_predict=512)

def embedding_similarity(a: str, b: str) -> float:
    """Returns the cosine similarity of two texts. The model is downloaded on first use."""
    global _embedding_model
    if _embedding_model is None:
        from sentence_transformers import SentenceTransformer
        _embedding_model = SentenceTransformer(EMBEDDING_MODEL)
    first, second = (list(map(float, vector)) for vector in _embedding_model.encode([a, b]))
    norm = math.sqrt(sum(x * x for x in first)) * math.sqrt(sum(y * y for y in second))
    return sum(x * y for x, y in zip(first, second)) / norm if norm else 0.0


def docker_command(container_name: str) -> List[str]:
    """The container for untrusted code: no network, no capabilities, read-only, bounded resources."""
    return [
        "docker", "run", "--rm", "-i",
        "--name", container_name,
        "--network", "none",
        "--read-only",
        "--tmpfs", "/tmp:rw,noexec,nosuid,size=16m",
        "--user", "65534:65534",
        "--cap-drop", "ALL",
        "--security-opt", "no-new-privileges",
        "--memory", "256m",
        "--memory-swap", "256m",
        "--cpus", "1",
        "--pids-limit", "64",
        CODE_TEST_IMAGE,
        "python", "-I", "-",
    ]


def _limit_output(limit: int):
    # The answer's code controls how much it prints, so don't let it fill the host's disk.
    resource.setrlimit(resource.RLIMIT_FSIZE, (limit, limit))


def run_code_in_docker(code: str, timeout_seconds: float = 30) -> Dict[str, object]:
    """
    Runs untrusted Python in a container and returns its result under "exit_code", "stdout"
    and "stderr", or "error" if it couldn't run. It never runs the code on this machine:
    model output is untrusted, so with no Docker the code doesn't run at all.
    """
    if shutil.which("docker") is None:
        return {"error": "Docker is not available, so the code was not run."}

    container_name = f"glia-code-test-{uuid.uuid4().hex}"
    timeout_seconds = min(float(timeout_seconds), CODE_TEST_MAX_SECONDS)
    with tempfile.TemporaryFile() as stdout, tempfile.TemporaryFile() as stderr:
        try:
            process = subprocess.run(docker_command(container_name), input=code.encode(), stdout=stdout, stderr=stderr,
                                     timeout=timeout_seconds,
                                     preexec_fn=(lambda: _limit_output(CODE_TEST_MAX_OUTPUT_BYTES)) if resource else None)
        except subprocess.TimeoutExpired:
            return {"error": f"The code did not finish within {timeout_seconds:g} seconds."}
        finally:
            # Stops the container if the client above was killed. It's already gone otherwise.
            subprocess.run(["docker", "rm", "-f", container_name], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        stdout.seek(0)
        stderr.seek(0)
        out = stdout.read().decode(errors="replace")
        err = stderr.read().decode(errors="replace")
    if max(len(out), len(err)) >= CODE_TEST_MAX_OUTPUT_BYTES:
        return {"error": f"The code produced more than {CODE_TEST_MAX_OUTPUT_BYTES} bytes of output."}
    if process.returncode in (125, 126, 127):  # docker's own failures, not the code's
        return {"error": f"Docker could not run the code: {err.strip()[:300]}"}
    return {"exit_code": process.returncode, "stdout": out, "stderr": err}


def connect_to_llm() -> "LLMClient":
    """Establishes a connection to the LLM."""
    logging.info("Connecting to LLM...")

    # Load configuration from the central config file
    config_file = project_root / "config.yaml"
    config_data = load_config(config_file)

    if config_data and 'llamacpp' in config_data:
        llamacpp_config = config_data['llamacpp']
        url = llamacpp_config.get("url", "http://127.0.0.1:8080/completion")
        enabled = is_on(llamacpp_config.get("enabled", False))
    else:
        logging.warning("llamacpp section not found in config.yaml. Using defaults.")
        url = "http://127.0.0.1:8080/completion"
        enabled = False

    return LLMClient(url=url, enabled=enabled)