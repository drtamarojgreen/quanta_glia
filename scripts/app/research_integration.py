"""
Main entry point for the research integration and evaluation framework.
This script demonstrates how to use the evaluation and scoring modules.
"""
import logging
import csv
import sys
import argparse
from pathlib import Path

# Add project root to the Python path to allow for absolute imports
# This is necessary to run the script directly
project_root = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(project_root))

from scripts.app.scoring import evaluate_answer, compare_answers
from scripts.app.research_tools import (
    connect_to_llm,
    create_research_topic,
    create_evaluation_points,
    load_evaluation_points_from_json,
)
# Conditionally import examples to avoid errors if the file is missing
try:
    from scripts.app.research_examples import EXAMPLES
except ImportError:
    EXAMPLES = None


def run_single_topic_evaluation(concept: str, llm_client, evaluation_points: list) -> list:
    """
    Runs a full research and evaluation cycle:
    1. Defines a concept.
    2. Creates a research topic.
    3. Gets an answer from the configured LLM.
    4. Evaluates the answer against the provided points and prints a report.

    Returns:
        A list of dictionaries, with each dictionary representing a row for a CSV report.
    """
    topic = create_research_topic(concept)
    print(f"--- Research Integration Run ---")
    print(f"Research Topic: {topic}\n")

    if not evaluation_points:
        logging.error("No evaluation points provided. Aborting.")
        return []

    print("Using Evaluation Points:")
    for point in evaluation_points:
        print(f"  - {point['text']} (type: {point['type']})")
    print("-" * 20 + "\n")

    # 3. Get an answer from the LLM
    answer = llm_client.get_answer(topic)
    if answer is None:
        logging.error("The LLM gave no answer, so there is nothing to evaluate. Is it enabled in config.yaml?")
        return []
    print(f"LLM Answer:\n---\n{answer}\n---\n")

    # 5. Evaluate the answer
    print("Evaluating Answer...")
    score, category_scores, details = evaluate_answer(answer, evaluation_points)
    print(f"\n--- Evaluation Report ---")
    print(f"Final Weighted Score: {score:.2f}")

    if category_scores:
        print("\nScores by Category:")
        for cat, cat_score in category_scores.items():
            print(f"  - {cat}: {cat_score:.2f}")

    print("Evaluation Details:")
    for d in details:
        status = 'PASS' if d['ok'] else 'FAIL'
        if d['informational']:
            status = 'INFO'
        evidence_str = f" (Evidence: {d['evidence']})" if d.get('evidence') is not None else ""
        duration_str = f" [{d['duration_ms']:.2f}ms]"
        print(f"  - {status}: {d['point']} ({d['note']}{evidence_str}){duration_str}")

    # 6. Prepare data for CSV report
    report_data = []
    for d in details:
        report_data.append({
            "RunName": concept,
            "AnswerID": "LLM_Generated",
            "OverallScore": f"{score:.2f}",
            "Category": d['category'],
            "CategoryScore": f"{category_scores.get(d['category'], 0.0):.2f}",
            "CheckText": d['point'],
            "CheckStatus": 'PASS' if d['ok'] else 'FAIL',
            "CheckNote": d['note'],
            "CheckEvidence": str(d.get('evidence', '')),
            "DurationMS": f"{d['duration_ms']:.4f}"
        })
    return report_data


def run_example_set(example: dict) -> list:
    """
    Runs an evaluation for a single example set from research_examples.
    This function handles both 'comparison' and 'individual' evaluation types.

    Returns:
        A list of dictionaries, with each dictionary representing a row for a CSV report.
    """
    print(f"--- Running Example: {example['name']} ---")
    print(f"Research Topic: {example['research_topic']}")

    evaluation_points = example['evaluation_points']
    answers = example['answers']

    report_data = []
    if example['evaluation_type'] == 'comparison':
        print(f"Comparing {len(answers)} pre-defined answers...")

        winner_idx, score_details = compare_answers(
            answers,
            [evaluation_points] * len(answers)
        )
        print(f"\nBest answer: Model {winner_idx + 1}")
        for idx, (score, category_scores, details) in enumerate(score_details):
            print(f"\n--- Model {idx + 1} Report ---")
            print(f"  Final Weighted Score: {score:.2f}")
            if category_scores:
                print("  Scores by Category:")
                for cat, cat_score in category_scores.items():
                    print(f"    - {cat}: {cat_score:.2f}")

            print("  Evaluation Details:")
            for d in details:
                status = 'PASS' if d['ok'] else 'FAIL'
                if d['informational']:
                    status = 'INFO'
                evidence_str = f" (Evidence: {d['evidence']})" if d.get('evidence') is not None else ""
                duration_str = f" [{d['duration_ms']:.2f}ms]"
                print(f"    - {status}: {d['point']} ({d['note']}{evidence_str}){duration_str}")

                report_data.append({
                    "RunName": example['name'],
                    "AnswerID": f"Model_{idx + 1}",
                    "OverallScore": f"{score:.2f}",
                    "Category": d['category'],
                    "CategoryScore": f"{category_scores.get(d['category'], 0.0):.2f}",
                    "CheckText": d['point'],
                    "CheckStatus": status,
                    "CheckNote": d['note'],
                    "CheckEvidence": str(d.get('evidence', '')),
                    "DurationMS": f"{d['duration_ms']:.4f}"
                })

    elif example['evaluation_type'] == 'individual':
        print(f"Evaluating {len(answers)} pre-defined answers individually...")
        for i, ans in enumerate(answers):
            print(f"\n--- Evaluating Answer {i+1} ---")
            if len(ans) > 100:
                print(f"Answer Snippet: {ans[:100]}...")
            else:
                print(f"Answer: {ans}")

            score, category_scores, details = evaluate_answer(ans, evaluation_points)
            print(f"Final Weighted Score: {score:.2f}")
            if category_scores:
                print("Scores by Category:")
                for cat, cat_score in category_scores.items():
                    print(f"  - {cat}: {cat_score:.2f}")

            print("Evaluation Details:")
            for d in details:
                status = 'PASS' if d['ok'] else 'FAIL'
                if d['informational']:
                    status = 'INFO'
                evidence_str = f" (Evidence: {d['evidence']})" if d.get('evidence') is not None else ""
                duration_str = f" [{d['duration_ms']:.2f}ms]"
                print(f"  - {status}: {d['point']} ({d['note']}{evidence_str}){duration_str}")

                report_data.append({
                    "RunName": example['name'],
                    "AnswerID": f"Answer_{i + 1}",
                    "OverallScore": f"{score:.2f}",
                    "Category": d['category'],
                    "CategoryScore": f"{category_scores.get(d['category'], 0.0):.2f}",
                    "CheckText": d['point'],
                    "CheckStatus": status,
                    "CheckNote": d['note'],
                    "CheckEvidence": str(d.get('evidence', '')),
                    "DurationMS": f"{d['duration_ms']:.4f}"
                })

    print("-" * 20 + "\n")
    return report_data


def write_evaluation_report_to_csv(report_data: list, filename: str):
    """Writes a detailed evaluation report to a CSV file."""
    if not report_data:
        logging.warning("No data to write to CSV report.")
        return

    headers = [
        "RunName", "AnswerID", "OverallScore", "Category",
        "CategoryScore", "CheckText", "CheckStatus",
        "CheckNote", "CheckEvidence", "DurationMS"
    ]

    try:
        with open(filename, 'w', newline='', encoding='utf-8') as csvfile:
            writer = csv.DictWriter(csvfile, fieldnames=headers)
            writer.writeheader()
            for row in report_data:
                writer.writerow(row)
        logging.info("Successfully wrote evaluation report to %s", filename)
    except IOError as e:
        logging.error("Failed to write CSV report to %s: %s", filename, e)

def main():
    """
    Main entry point. Parses command-line arguments to determine which evaluation to run.
    """
    logging.basicConfig(level=logging.INFO, format='%(levelname)s: %(message)s')

    parser = argparse.ArgumentParser(
        description="Run research integration and evaluation tasks.",
        formatter_class=argparse.RawTextHelpFormatter
    )
    parser.add_argument(
        "--concept",
        type=str,
        help="Run a single evaluation for the given research concept using the LLM."
    )
    if EXAMPLES is not None:
        parser.add_argument(
            "--run-examples",
            action="store_true",
            help="Run all predefined examples from research_examples.py.\n(Uses pre-canned answers, does not call the LLM)."
        )
    parser.add_argument(
        "--output-csv",
        type=str,
        help="Path to save a detailed evaluation report in CSV format."
    )
    parser.add_argument(
        "--eval-file",
        type=str,
        help="Path to a JSON file containing evaluation points to use instead of generating them."
    )

    args = parser.parse_args()

    all_report_data = []
    if args.run_examples:
        print("--- Running All Predefined Examples ---")
        for example in EXAMPLES:
            report_data = run_example_set(example)
            all_report_data.extend(report_data)
    else:
        # This is the single-topic evaluation path
        llm_client = connect_to_llm()
        concept_to_run = args.concept if args.concept else "TissLang"

        eval_points = []
        if args.eval_file:
            eval_points = load_evaluation_points_from_json(args.eval_file)
            if not eval_points:
                logging.error("Could not load evaluation points from file. Aborting.")
                sys.exit(1)
        else:
            topic = create_research_topic(concept_to_run)
            eval_points = create_evaluation_points(topic)

        report_data = run_single_topic_evaluation(concept_to_run, llm_client, eval_points)
        all_report_data.extend(report_data)

    if args.output_csv:
        write_evaluation_report_to_csv(all_report_data, args.output_csv)

    print("\n" + "-" * 20)
    print("Run complete.")

if __name__ == "__main__":
    main()
