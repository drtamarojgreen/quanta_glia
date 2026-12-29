#!/usr/bin/env python3

"""
QuantaGlia-Pruner

This script is responsible for the intelligent, automated maintenance of the
QuantaGlia knowledge base. It periodically evaluates repositories for
redundancy, obsolescence, and low impact, and then merges, archiving, or
deleting them based on configurable thresholds.
"""

import math
import os
import stat
import re
import sys
import logging
import shutil
import argparse
from datetime import datetime, timedelta
from pathlib import Path
from dataclasses import dataclass
from typing import List, Literal

# Add the project root to the Python path to allow for absolute imports
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from scripts.utils import load_config, main_settings, setup_pruner_logger

# --- Typed Data Models (as per Phase II spec) ---

DecisionType = Literal["DELETE", "ARCHIVE", "REVIEW", "KEEP"]

@dataclass
class RepoRecord:
    """A data class to hold information about a repository being evaluated."""
    name: str
    path: Path
    last_activity_at: datetime
    # Mocked scores for Phase II - real values will come from other Quanta modules
    usage_score: float = 0.0       # 0.0 (unused) to 1.0 (heavily used)
    redundancy_score: float = 0.0  # 0.0 (unique) to 1.0 (highly redundant)
    ethics_risk_score: float = 0.0 # 0.0 (no risk) to 1.0 (high risk)

@dataclass
class PruneDecision:
    """A data class to hold the outcome of a pruning evaluation."""
    repo_name: str
    decision: DecisionType
    final_score: float
    reasons: List[str]
    dry_run: bool
    policy_verdict: Literal["ALLOW", "DENY"] = "ALLOW"


# --- Core Logic Functions (as per Phase II spec) ---

def calculate_composite_score(repo: 'RepoRecord', age_days: int, weights: dict, age_threshold_days: int = 365) -> float:
    """
    Calculates a composite score for a repository based on multiple factors.
    In Phase II, most scores are mocked. The age score is normalized.
    A higher score indicates a higher likelihood of being pruned.
    """
    # Normalize age: it counts in full from age_threshold_days on.
    # A higher age gives a higher score.
    normalized_age = min(age_days / float(age_threshold_days), 1.0)

    # Scores are assumed to be between 0.0 and 1.0
    # For usage, a lower score is worse, so we use (1 - usage_score)
    usage_contribution = (1.0 - repo.usage_score) * weights.get('usage', 0.0)
    age_contribution = normalized_age * weights.get('age', 0.0)
    redundancy_contribution = repo.redundancy_score * weights.get('redundancy', 0.0)
    ethics_contribution = repo.ethics_risk_score * weights.get('ethics_risk', 0.0)

    total_score = (
        usage_contribution +
        age_contribution +
        redundancy_contribution +
        ethics_contribution
    )
    return round(total_score, 4)

def make_pruning_decision(score: float, thresholds: dict) -> (DecisionType, str):
    """Makes a pruning decision based on the composite score and configured thresholds."""
    # Check from highest threshold to lowest
    if score >= thresholds.get('delete', 1.1): # Default to unachievable
        return "DELETE", f"Score ({score}) meets or exceeds DELETE threshold ({thresholds.get('delete')})"
    elif score >= thresholds.get('archive', 1.1):
        return "ARCHIVE", f"Score ({score}) meets or exceeds ARCHIVE threshold ({thresholds.get('archive')})"
    elif score >= thresholds.get('review', 1.1):
        return "REVIEW", f"Score ({score}) meets or exceeds REVIEW threshold ({thresholds.get('review')})"
    else:
        return "KEEP", f"Score ({score}) is below all action thresholds"

def get_ethical_verdict(repo_name: str, decision: DecisionType) -> (Literal["ALLOW", "DENY"], str):
    """
    Simulates a call to QuantaEthos for an ethical verdict on a proposed action.
    In Phase II, this is a simple mock. It will deny actions on repos with
    'critical' or 'protected' in their name.
    """
    if decision in ["DELETE", "ARCHIVE"]:
        # This check simulates a policy from QuantaEthos
        if "critical" in repo_name.lower() or "protected" in repo_name.lower():
            return "DENY", "Ethical governor blocked action on a protected repository."
    return "ALLOW", "Action approved by ethical governor."

DEPENDENCY_MANIFESTS = ("requirements.txt", "package.json", "go.mod", "pom.xml")


def read_numbers(section: dict, key: str) -> dict:
    """The numbers of a map in the pruning configuration. Raises ValueError for anything else."""
    values = section.get(key) or {}
    if not isinstance(values, dict):
        raise ValueError(f"pruning.{key} has to be a map of numbers")
    numbers = {}
    for name, value in values.items():
        try:
            number = float(value)
        except (TypeError, ValueError):
            number = math.nan
        if not math.isfinite(number):
            raise ValueError(f"pruning.{key}.{name} isn't a number: {value!r}")
        numbers[name] = number
    return numbers


def read_age_threshold(section: dict):
    """pruning.age_threshold_days, or None without one. Raises ValueError if it isn't a whole number of days."""
    if 'age_threshold_days' not in section:
        return None
    text = str(section['age_threshold_days'])
    if not re.fullmatch(r'[0-9]{1,10}', text) or not 0 < int(text) <= 2147483647:
        raise ValueError(f"pruning.age_threshold_days has to be a whole number of days, 1 or more: {text!r}")
    return int(text)


def names_limit(config_path) -> bool:
    """Whether a line of the file starts with age_threshold_days, which it then means to set."""
    with open(config_path, encoding='utf-8-sig') as config:
        return any(line.lstrip().startswith('age_threshold_days') for line in config)


def latest_change(repository: Path) -> float:
    """
    When the repository's most recent file was changed, leaving out .git and links. Without a
    file it is the directory's date. Raises OSError if that can't be read.
    """
    def unreadable(error):
        raise error

    newest = None
    for folder, folders, files in os.walk(repository, onerror=unreadable):
        folders[:] = [name for name in folders if name != ".git"]
        for name in files:
            if name == ".git":
                continue
            info = os.lstat(os.path.join(folder, name))
            if stat.S_ISREG(info.st_mode) and (newest is None or info.st_mtime > newest):
                newest = info.st_mtime
    return repository.stat().st_mtime if newest is None else newest


def build_dependency_map(knowledge_base: Path) -> set:
    """
    The repositories that another one's manifest names exactly, as RESTRICTIONS.md requires.
    Raises OSError if a folder or manifest can't be read, as a dependency could then be pruned.
    """
    names = {entry.name for entry in knowledge_base.iterdir() if entry.is_dir()}
    patterns = {name: re.compile(rf"(?<![\w.-]){re.escape(name)}(?![\w-]|\.(?!git\b)\w)") for name in names}

    def unreadable(error):
        raise error

    dependencies = set()
    for folder, _, files in os.walk(knowledge_base, onerror=unreadable):
        for manifest in set(files).intersection(DEPENDENCY_MANIFESTS):
            path = Path(folder) / manifest
            owner = path.relative_to(knowledge_base).parts[0]  # its own name doesn't make it a dependency
            text = path.read_text(encoding="utf-8", errors="replace")
            dependencies.update(name for name in names if name != owner and patterns[name].search(text))
    return dependencies


def run_pruning(args):
    """Contains the core logic for pruning."""
    logger = setup_pruner_logger()
    if args.verbose:
        logger.setLevel(logging.DEBUG)
        logger.debug("Verbose logging enabled by --verbose flag.")

    logger.info("Starting QuantaGlia Pruner.")

    config_data = load_config(args.config)
    if config_data is None:
        logger.error("Failed to load configuration. Exiting.")
        sys.exit(1)

    # --- Load Configuration ---
    main_config = main_settings(config_data)
    pruning_config = dict(config_data.get('pruning', {}))
    if 'age_threshold_days' in main_config:  # glia takes it outside the section as well
        pruning_config.setdefault('age_threshold_days', main_config['age_threshold_days'])

    KNOWLEDGE_BASE = Path(main_config.get("knowledge_base", "./knowledge_base"))
    ARCHIVE_PATH = Path(pruning_config.get("archive_path", "repo_archive/"))
    
    # Determine strategy: CLI flag > config file > default
    strategy = args.strategy or pruning_config.get("default_strategy", "conservative")
    
    try:
        weights = read_numbers(pruning_config, 'scoring_weights')
        thresholds = read_numbers(pruning_config, 'decision_thresholds')
        age_threshold = read_age_threshold(pruning_config)
        if age_threshold is None and names_limit(args.config):
            raise ValueError("age_threshold_days is in the configuration and can't be read: it needs the form 'age_threshold_days: DAYS'")
    except ValueError as error:
        logger.error(f"Invalid configuration: {error}")
        print(f"Error: {error}", file=sys.stderr)
        sys.exit(1)

    logger.info(f"Knowledge base: {KNOWLEDGE_BASE}")
    logger.info(f"Archive path: {ARCHIVE_PATH}")
    logger.info(f"Pruning strategy: {strategy.upper()}")

    if args.dry_run:
        logger.info("Performing a DRY RUN. No files will be changed.")
        print("--- DRY RUN ---")

    if not KNOWLEDGE_BASE.is_dir():
        logger.error(f"Knowledge base directory not found at: {KNOWLEDGE_BASE}")
        print(f"Error: Knowledge base directory not found at: {KNOWLEDGE_BASE}", file=sys.stderr)
        sys.exit(1)

    try:
        dependencies = build_dependency_map(KNOWLEDGE_BASE)
    except OSError as error:
        logger.error(f"Unable to read the dependencies: {error}")
        print(f"Error: unable to read the dependencies, so nothing was pruned: {error}", file=sys.stderr)
        sys.exit(1)
    archive_location = ARCHIVE_PATH.resolve()
    failed = 0

    now = datetime.now()
    logger.info(f"Scanning {KNOWLEDGE_BASE} for repositories...")

    for repo_dir in sorted(KNOWLEDGE_BASE.iterdir()):
        if repo_dir.is_dir():
            if repo_dir.is_symlink():
                logger.info(f"Left {repo_dir.name}: it is a link, not a repository of the knowledge base.")
                continue
            location = repo_dir.resolve()
            if location == archive_location or location in archive_location.parents:
                logger.info(f"Left {repo_dir.name}: the archive is in it.")
                continue
            try:
                mtime = latest_change(repo_dir)
                last_modified_date = datetime.fromtimestamp(mtime)
                age = now - last_modified_date
                
                repo_record = RepoRecord(
                    name=repo_dir.name,
                    path=repo_dir,
                    last_activity_at=last_modified_date
                )

                score = calculate_composite_score(repo_record, age.days, weights, age_threshold or 365)
                decision, reason = make_pruning_decision(score, thresholds)
                # Whatever it scores, nothing younger than the limit goes.
                if age_threshold and age.days < age_threshold and decision in ["DELETE", "ARCHIVE"]:
                    decision, reason = "REVIEW", f"{age.days} days is under age_threshold_days ({age_threshold})"

                prune_decision = PruneDecision(
                    repo_name=repo_record.name,
                    decision=decision,
                    final_score=score,
                    reasons=[reason],
                    dry_run=args.dry_run
                )

                # --- Ethical Governor Check ---
                policy_verdict, policy_reason = "ALLOW", "Action approved by ethical governor."
                if decision in ["DELETE", "ARCHIVE"]:
                    policy_verdict, policy_reason = get_ethical_verdict(repo_record.name, decision)
                
                prune_decision.policy_verdict = policy_verdict

                log_extra = {
                    "event": "prune_decision",
                    "repo_name": prune_decision.repo_name,
                    "decision": prune_decision.decision,
                    "reason": ", ".join(prune_decision.reasons),
                    "score": prune_decision.final_score,
                    "dry_run": prune_decision.dry_run,
                    "policy_verdict": prune_decision.policy_verdict,
                }

                if policy_verdict == "DENY":
                    logger.warning(f"Action '{decision}' on {repo_record.name} was blocked by ethical governor. Reason: {policy_reason}", extra=log_extra)
                    print(f"BLOCKED {decision} on {repo_record.name} by ethical governor.")
                    continue # Skip to the next repo

                logger.info(f"Evaluated {repo_record.name}: Score={score}, Decision={decision}", extra=log_extra)

                if decision in ["DELETE", "ARCHIVE"] and repo_record.name in dependencies:
                    logger.warning(f"Action '{decision}' on {repo_record.name} was blocked: it is a dependency.", extra=log_extra)
                    print(f"BLOCKED {decision} on {repo_record.name}: another repository depends on it.")
                    continue

                # --- Execute Action ---
                if decision == "ARCHIVE":
                    destination = ARCHIVE_PATH / repo_record.name
                    if os.path.lexists(destination):
                        # shutil.move would put it inside the one that was archived before.
                        logger.error(f"Not archived: {destination} exists already.", extra=log_extra)
                        print(f"Error: {repo_record.name} wasn't archived, as {destination} exists already.", file=sys.stderr)
                        failed += 1
                    elif args.dry_run:
                        print(f"[DRY RUN] Would archive {repo_record.name} to {destination}")
                    else:
                        try:
                            ARCHIVE_PATH.mkdir(parents=True, exist_ok=True)
                            shutil.move(str(repo_record.path), str(destination))
                            print(f"Archived {repo_dir.name} to {destination}")
                            logger.info(f"Archived {repo_record.name}", extra=log_extra)
                        except Exception as e:
                            logger.error(f"Failed to archive {repo_record.name}: {e}", extra=log_extra)
                            print(f"Error: unable to archive {repo_record.name}: {e}", file=sys.stderr)
                            failed += 1

                elif decision == "DELETE":
                    if strategy == "aggressive":
                        if args.dry_run:
                            print(f"[DRY RUN] Would DELETE {repo_record.name}")
                        else:
                            try:
                                shutil.rmtree(repo_record.path)
                                print(f"DELETED {repo_record.name}")
                                logger.info(f"Deleted {repo_record.name}", extra=log_extra)
                            except Exception as e:
                                logger.error(f"Failed to delete {repo_record.name}: {e}", extra=log_extra)
                                print(f"Error: unable to remove {repo_record.name}: {e}", file=sys.stderr)
                                failed += 1
                    else:
                        logger.warning(f"DELETE action for {repo_record.name} blocked. Strategy is '{strategy}', not 'aggressive'.", extra=log_extra)
                        print(f"SKIPPED DELETE of {repo_record.name} (strategy is '{strategy}')")

                elif decision == "REVIEW":
                    print(f"Flagged for REVIEW: {repo_record.name} (Score: {score})")

            except FileNotFoundError:
                logger.warning(f"Could not stat directory {repo_dir}, it may have been removed.")
            except OSError as error:
                logger.error(f"Left {repo_dir.name}: its file dates can't be read: {error}")
                print(f"Error: {repo_dir.name} was left, as its file dates can't be read: {error}", file=sys.stderr)
                failed += 1

    if failed:
        sys.exit(1)


def main():
    """Parses command-line arguments and kicks off the pruner."""
    parser = argparse.ArgumentParser(description="QuantaGlia Knowledge Base Pruner.")
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="Perform a dry run, showing what would be pruned without making changes."
    )
    parser.add_argument(
        "-c", "--config",
        default="config.yaml",
        help="Path to the configuration file (default: config.yaml)"
    )
    parser.add_argument(
        "--force",
        action="store_true",
        help="Force a run, ignoring any configured schedule (feature not yet implemented)."
    )
    parser.add_argument(
        "--verbose",
        action="store_true",
        help="Increase logging verbosity to DEBUG for this run."
    )
    parser.add_argument(
        "--strategy",
        choices=['conservative', 'aggressive'],
        default=None, # Default is read from config
        help="Override the pruning strategy for this run ('conservative' or 'aggressive')."
    )
    args = parser.parse_args()
    run_pruning(args)


if __name__ == "__main__":
    main()
