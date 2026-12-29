import os
import re
import subprocess
import shutil
import logging
from pathlib import Path
import sys
import logging
import json
from datetime import datetime

class JsonFormatter(logging.Formatter):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)

    def format(self, record):
        log_record = {
            "timestamp": datetime.utcfromtimestamp(record.created).isoformat() + "Z",
            "level": record.levelname,
            "message": record.getMessage(),
            "name": record.name,
            "filename": record.filename,
            "funcName": record.funcName,
            "lineno": record.lineno,
        }
        if hasattr(record, "correlation_id"):
            log_record["correlation_id"] = record.correlation_id
        return json.dumps(log_record)


def setup_logger(log_path='quantaglia.log', level=logging.INFO, name='QuantaGlia'):
    """
    Sets up a generic logger that uses the JsonFormatter.
    """
    logger = logging.getLogger(name)
    logger.setLevel(level)
    logger.propagate = False

    # Prevent duplicate handlers
    if logger.hasHandlers():
        logger.handlers.clear()

    # File handler with JSON formatter
    file_handler = logging.FileHandler(log_path, mode='a')
    file_handler.setFormatter(JsonFormatter())
    logger.addHandler(file_handler)

    # Console handler for errors
    console_handler = logging.StreamHandler(sys.stderr)
    console_handler.setLevel(logging.ERROR)
    console_handler.setFormatter(logging.Formatter('%(asctime)s - %(levelname)s - %(message)s'))
    logger.addHandler(console_handler)

    return logger

def _without_comment(value):
    """The value without a comment after it. A # inside quotes is part of the value."""
    if value[:1] in ("'", '"'):
        quote = value[0]
        end = value.find(quote, 1)
        while end > 0:
            rest = value[end + 1:]
            if quote == "'" and rest.startswith("'"):  # '' is a quote inside single quotes
                end = value.find(quote, end + 2)
                continue
            if not rest.strip() or rest.lstrip().startswith('#'):
                return value[:end + 1]
            end = value.find(quote, end + 1)
        return value
    if value.startswith('#'):
        return ''
    return re.split(r'\s#', value, maxsplit=1)[0].rstrip()


def _unquoted(value):
    if len(value) > 1 and value[0] == value[-1] and value[0] in ("'", '"'):
        inner = value[1:-1]
        return inner.replace("''", "'") if value[0] == "'" else inner
    return value


def _value(text):
    """What a value in the file stands for. A quoted one is always text."""
    if text.startswith('[') and text.endswith(']'):
        items = re.findall(r"""\s*('(?:[^']|'')*'|"[^"]*"|[^,]+)""", text[1:-1])
        return [_unquoted(item.strip()) for item in items if item.strip()]
    if text.lower() in ('true', 'false'):
        return text.lower() == 'true'
    if text.isdecimal():
        return int(text)
    return _unquoted(text)


def load_config(config_path="config.yaml"):
    """
    Loads configuration from a given YAML file path.
    A simple YAML parser: values, lists and sections at the top, and in a section values, lists
    and one map for a key. Deeper structures aren't supported. Numbers with a point stay text.
    """
    config = {}
    try:
        with open(config_path, 'r', encoding='utf-8-sig') as f:
            lines = f.readlines()
    except FileNotFoundError:
        logging.error(f"Configuration file not found at {config_path}")
        return None

    current_section = None  # the key at the top that has no value of its own
    current_key = None      # the same in the section
    parent_indentation = 0  # of current_key

    for raw_line in lines:
        indentation = len(raw_line) - len(raw_line.lstrip(' \t'))
        line = raw_line.strip()

        if not line or line.startswith('#') or (indentation == 0 and line in ('---', '...')):
            continue

        if line == '-' or line.startswith('- '):
            item = _unquoted(_without_comment(line[1:].strip()))
            if current_section is None:
                logging.warning(f"Could not parse line: {line}")
            elif current_key is not None and indentation >= parent_indentation:
                if isinstance(config[current_section][current_key], list):
                    config[current_section][current_key].append(item)
            elif isinstance(config[current_section], list):
                config[current_section].append(item)
            elif not config[current_section]:
                config[current_section] = [item]  # a list at the top
            else:
                logging.warning(f"Could not parse line: {line}")
            continue

        parts = re.match(r"([^:]+?)\s*:\s*(.*)$", line)
        if not parts:
            logging.warning(f"Could not parse line: {line}")
            continue
        key = _unquoted(parts.group(1))
        value = _without_comment(parts.group(2))

        if indentation == 0:
            current_key = None
            if value:
                current_section = None
                config[key] = _value(value)
            else:
                current_section = key
                if not isinstance(config.get(key), dict):
                    config[key] = {}
            continue

        if current_section is None or not isinstance(config[current_section], dict):
            logging.warning(f"Could not parse line: {line}")
            continue
        section = config[current_section]

        if current_key is not None and indentation > parent_indentation and value:
            held = section[current_key]
            if not held or isinstance(held, dict):  # deeper keys make it a map
                held = held or {}
                held[key] = _value(value)
                section[current_key] = held
                continue

        if value:
            current_key = None
            section[key] = _value(value)
        else:
            current_key = key
            parent_indentation = indentation
            section[key] = []
    return config

def is_on(value):
    """Whether a setting says yes. Any text would count as true by itself, "false" as well."""
    return str(value).strip().lower() in ('true', 'yes', 'on', '1')


def main_settings(config):
    """
    The main settings, from the places config.yaml has them: the glia section, the top of the
    file, then the main section, each over the one before.
    """
    settings = {}
    if isinstance(config.get('glia'), dict):
        settings.update(config['glia'])
    for key, value in config.items():
        if not isinstance(value, dict):
            settings[key] = value
        elif not value:
            settings[key] = ''  # a key with nothing after it
    if isinstance(config.get('main'), dict):
        settings.update(config['main'])
    for key in ('knowledge_base', 'repo_cache'):
        if key in settings and not settings[key]:
            del settings[key]
    topics = settings.get('target_topics')
    if isinstance(topics, str):  # with commas, as glia reads it
        settings['target_topics'] = [topic.strip() for topic in topics.split(',') if topic.strip()]
    if str(settings.get('max_repos', '')).isdecimal():
        settings['max_repos'] = int(settings['max_repos'])
    else:
        settings.pop('max_repos', None)
    return settings


def require_safe_cache(cache, knowledge_base):
    """The cache is emptied after a run, so it can't be or hold the work or the knowledge base."""
    emptied = Path(cache).resolve()
    for kept in (Path.cwd().resolve(), Path(knowledge_base).resolve()):
        if emptied == kept or emptied in kept.parents:
            print(f"Error: repo_cache is emptied after a run, and {emptied} holds {kept}. Set another directory.", file=sys.stderr)
            sys.exit(1)


def clone_repo(repo_url, repo_cache_path):
    """
    Clones a repository from a URL or copies it from a local path into the repo cache.
    """
    repo_name = repo_url.split('/')[-1].replace('.git', '')
    dest_path = repo_cache_path / repo_name
    if dest_path.exists():
        logging.info(f"Repo {repo_name} already in cache. Skipping.")
        return dest_path

    # Check if the repo_url is a local directory
    if os.path.isdir(repo_url):
        logging.info(f"Local directory detected at {repo_url}. Copying to cache.")
        try:
            shutil.copytree(repo_url, dest_path)
            logging.info(f"Copied local directory: {repo_url} to {dest_path}")
            return dest_path
        except Exception as e:
            logging.error(f"Failed to copy local directory {repo_url}: {e}")
            return None

    # If not a local directory, assume it's a git repository URL
    try:
        subprocess.run(["git", "clone", "--depth=1", "--", repo_url, str(dest_path)], check=True)
        logging.info(f"Cloned repo: {repo_url}")
        return dest_path
    except subprocess.CalledProcessError:
        logging.error(f"Failed to clone repo: {repo_url}")
        return None

def prune_cache(repo_cache_path):
    """
    Removes all directories from the repo cache.
    """
    # Ensure the cache directory exists before trying to iterate over it
    if not repo_cache_path.exists():
        logging.warning(f"Repo cache directory not found at {repo_cache_path}. Nothing to prune.")
        return

    for repo_dir in repo_cache_path.iterdir():
        if repo_dir.is_dir():
            shutil.rmtree(repo_dir)
    logging.info(f"Pruned repo cache at {repo_cache_path}.")

# --- New Logging Implementation from Phase I ---

class PrunerJsonFormatter(logging.Formatter):
    """
    A custom logging formatter that outputs log records in a structured JSONL
    format, as specified for the QuantaGlia-Pruner.
    """
    def format(self, record):
        """
        Formats a log record into a JSON string.

        The log record is expected to have additional data passed via the
        `extra` dictionary when logging.

        Required extra fields:
        - event (str): The type of event being logged (e.g., 'prune_decision').
        - repo_name (str): The name of the repository being evaluated.
        - decision (str): The action taken (e.g., 'ARCHIVE', 'DELETE', 'KEEP').
        - reason (str): The justification for the decision.
        - age_days (int): The calculated age of the repository in days.
        - dry_run (bool): Whether the operation was a dry run.
        """
        # Start with the basic structure
        log_object = {
            "timestamp": datetime.utcfromtimestamp(record.created).isoformat() + "Z",
            "actor": "QuantaGlia-Pruner",
        }

        # Add fields from the `extra` dictionary, providing defaults
        log_object.update({
            "event": getattr(record, "event", "undefined"),
            "repo_name": getattr(record, "repo_name", "n/a"),
            "decision": getattr(record, "decision", "n/a"),
            "reason": getattr(record, "reason", "n/a"),
            "age_days": getattr(record, "age_days", -1),
            "dry_run": getattr(record, "dry_run", False),
        })

        # Add the standard message if it exists and is not the main dict
        if record.getMessage():
             log_object['message'] = record.getMessage()

        return json.dumps(log_object)

def setup_pruner_logger(log_path='quantaglia.log', level=logging.INFO):
    """
    Sets up a dedicated logger for the pruner that uses the PrunerJsonFormatter.

    This creates a  "new" logger instance to avoid interfering with the root
    logger or other loggers that may be in use.

    Args:
        log_path (str): The path to the log file.
        level (int): The logging level (e.g., logging.INFO).

    Returns:
        logging.Logger: A configured logger instance.
    """
    logger = logging.getLogger("QuantaGlia-Pruner")
    logger.setLevel(level)
    logger.propagate = False  # Prevent logs from bubbling up to the root logger

    # Remove any existing handlers to prevent duplicate output
    if logger.hasHandlers():
        logger.handlers.clear()

    # Create a file handler to write to the log file
    handler = logging.FileHandler(log_path, mode='a')
    handler.setFormatter(PrunerJsonFormatter())
    logger.addHandler(handler)

    return logger
