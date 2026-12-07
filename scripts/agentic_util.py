"""Scaffold keeping the old scripts.agentic_util import path working.

The helpers moved to the agent_utils package in commit a97ad4c. New code should
import from agent_utils directly.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from agent_utils import call_llm, generate_timestamped_filename, load_content, save_output, setup_logging

__all__ = ["call_llm", "generate_timestamped_filename", "load_content", "save_output", "setup_logging"]
