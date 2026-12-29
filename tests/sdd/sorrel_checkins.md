# SORREL Checkins - Glia Architectural Governance

- glia_modular_xml_sip: Transition glia command registry to data-driven rules/rules.xml.
- glia_numeric_evidence_sip: Refactor all SDD cards and facts to use 100% numeric empirical measurements.
- glia_discovery_rule_sip: Implement `discover sdd` and `discover facts` in glia CLI.
- glia_reasoning_gates_sip: Implement `gate-check` to validate Reasoning Gates.
- glia_structural_audit_sip: Implement `restrictions` to enforce structural construction rules.
- glia_health_scoring_sip: Implement `score` to calculate structural health index.
- glia_shell_consolidation_sip: Consolidate shell execution into shell_utils.h to reduce repetition.
- glia_tui_advancement_sip: Advance the TUI to integrate all glia commands and provide descriptive help.
- glia_scoring_refinement_sip: Resolve rules discovery and fix false positives in structural auditing.
- glia_tui_command_palette_sip: Implement global command palette with fuzzy matching in status TUI.
- glia_tui_status_bar_sip: Implement always-visible status bar with mode and health indicators.
- glia_tui_tabs_sip: Implement tab-based navigation for Dashboard and Workspace views.
- glia_tui_theme_system_sip: Implement theme switching system (Default, High-Contrast) with state persistence.
- glia_tui_help_breadcrumbs_sip: Implement contextual help pane and breadcrumb navigation.
- glia_fact_enforcement_sip: Check every SDD measurement against its fact, and fail the suite when one does not hold.
- [x] Use the ODT-required `.fact` extension for SDD specification files and update cardrunner references.
- [x] Run the migrated SDD suite and confirm every paired card reports Results that meet its same-named fact.
- [x] Correct the SDD paths: cards in tests/sdd/cards and facts in tests/sdd/facts, as data/bypass.xml names them. bypass.xml and the expected facts are not edited.
- [x] Owner: restore tests/sorrel/sorrel_cli_invocation_sip.cpp and tests/sorrel/sorrel_create_file_sip.cpp, or retire their three bypass entries.

---

<!-- The checkins of the SORREL card runner, kept as they were written. Their tests/sorrel/ and tests/sorrel/sdd/ paths are now in tests/sdd/. -->

# SORREL Checkins - Future Work for card_runner.cpp

- report_generation(): Output execution trace to .report files. (Done)
- decorator_logic_complex(): Support complex decorator logic (@requires). (Done)
- sip_revert_hardcoded_levels: Remove hardcoded Level labels from generic runner output. (Done)
- sip_decorator_is: Implement `// @Is key == value` decorator to validate system state. (Done)
- sip_decorator_needs: Implement `// @Needs key == value` decorator to enforce prerequisites. (Done)
- sip_decorator_results: Implement `// @Results key == value` decorator to observe card outputs. (Done)
- sip_restructure_facts_file: Update `environment.facts` to use the proper `Is`, `Needs`, and `Results` prefixes. (Done)
- sip_indexed_facts_storage: Modify `card_runner.cpp` to use level-indexed storage. (Done)
- sip_level_prefixed_parsing: Update fact parsing to handle `Level key = value` syntax. (Done)
- sip_level_categorized_reporting: Display stored facts grouped by levels in report. (Done)
- sip_level_aware_validation: Update decorator evaluation to use indexed facts. (Done)
- sip_create_validation_facts: Create `tests/sorrel/sdd/facts/validation.facts` with specific level-prefixed facts for testing. (Done)
- sip_execute_with_validation_facts: Execute the runner with the newly created facts file and verify correct behavior. (Done)
- sip_card_check_disk_space: Create `check_disk_space.cpp` using `@Needs disk_space == high` and verify execution. (Done)
- sip_recursive_card_discovery: Update `card_runner.cpp` to use `fs::recursive_directory_iterator` to find cards in subdirectories. (Error: Technical detour, misidentified 'Class' as directory-based)
- sip_class_aware_reporting: Modify runner output to include the "Class". (Error: Attached to directory-based model)
- sip_structure_network_class: Move network-related cards into a `network/` class. (Error: Directory-based grouping)
- sip_structure_system_class: Move system-related cards into a `system/` class. (Error: Directory-based grouping)
- sip_define_multicard_syntax: Define the syntax for multiple `@Card` definitions within a single `.cpp` file (the Class). (Done)
- sip_runner_multicard_parsing: Update `card_runner.cpp` to parse a single `.cpp` file into multiple logical cards with independent decorators. (Done)
- sip_multicard_execution_proxy: Implement a mechanism to execute a specific card from a multi-card class file. (Done)
- sip_define_situation_fact_syntax: Define the `Situation: Name` syntax for grouping facts within a `.facts` file. (Done)
- sip_runner_situation_parsing: Update `card_runner.cpp` to index facts by Situation in addition to Level. (Done)
- sip_decorator_situation: Implement the `@Situation` decorator to filter which facts a card observes. (Done)
- scenario_parsing(): Start implementing parsing of .scenario files.

- sorrel_sip_test_limit_sip: Run one targeted test, and stop it at its time limit
  - Started: 2026-12-28T18:58:03Z
  - Test: exit=0 ms=2837 limit=30s python3 -m pytest tests/bdd/test_sip_time_bdd.py -q -p no:cacheprovider
  - Closed: 2026-12-28T18:58:59Z

- sorrel_sip_failure_limit_sip: Stop a sip that keeps failing or runs out of time, so that it is split
  - Started: 2026-12-28T18:58:59Z
  - Test: exit=5 ms=221 limit=20s python3 -m pytest tests/bdd/test_sip_time_bdd.py -q -p no:cacheprovider -k erroring or out_of_time
  - Test: exit=0 ms=2554 limit=20s python3 -m pytest tests/bdd/test_sip_time_bdd.py -q -p no:cacheprovider -k erroring or out_of_time
  - Closed: 2026-12-28T18:59:50Z

- sorrel_sips_completion_time_sip: sorrel sips lists when each sip completed and how long it took
  - Started: 2026-12-28T18:59:50Z
  - Limit: 600s
  - Test: exit=0 ms=301 limit=15s python3 -m pytest tests/bdd/test_sip_time_bdd.py -q -p no:cacheprovider -k listing
  - Closed: 2026-12-28T19:00:15Z

- glia_sips_panel_time_sip: The Sips panel shows completion time and duration, in each language
  - Started: 2026-12-28T19:00:15Z
  - Limit: 600s
  - Test: exit=0 ms=422 limit=20s python3 -m pytest tests/bdd/test_sip_time_bdd.py tests/bdd/test_menu_and_languages_bdd.py -q -p no:cacheprovider -k panel_has_the_completion or marked_text or catalog_has
  - Closed: 2026-12-28T19:00:43Z

- glia_update_link_replaces_directory_sip: A link that takes a directory's place is committed
  - Started: 2026-12-28T19:00:43Z
  - Limit: 300s
  - Test: exit=0 ms=1994 limit=15s python3 -m pytest tests/bdd/test_work_panels_bdd.py -q -p no:cacheprovider -k link_in_the_place or file_in_the_place or directory_replaces_a_link or written_through_a_link
  - Closed: 2026-12-28T19:00:55Z

- glia_update_local_requirements_sip: Untracked source: replace, remove, skip ignored and binaries, commit onto upstream
  - Started: 2026-12-28T19:00:55Z
  - Limit: 180s
  - Test: exit=0 ms=4343 limit=20s python3 -m pytest -q -p no:cacheprovider tests/bdd/test_work_panels_bdd.py -k plain_directory_is_mirrored or follows_on_from_upstream or replaced_not_merged or source_ignores_is_not_copied or compiled_files or update_local_button
  - Closed: 2026-12-28T19:01:00Z

- visionlint_fixes_sip: VisionLint edits the named line and reports only real findings
  - Started: 2026-12-28T19:01:00Z
  - Limit: 180s
  - Test: exit=0 ms=445 limit=20s python3 -m pytest -q -p no:cacheprovider tests/bdd/test_tool_fixes_bdd.py -k finding or line_that_the_log or line_endings or changed_nothing or whole_path or link_to_nowhere or usage_needs
  - Closed: 2026-12-28T19:01:00Z

- sorrel_cli_fixes_sip: sorrel reports results, options and settings correctly
  - Started: 2026-12-28T19:01:00Z
  - Limit: 180s
  - Test: exit=0 ms=386 limit=20s python3 -m pytest -q -p no:cacheprovider tests/bdd/test_tool_fixes_bdd.py -k sorrel or option_alone or mistyped
  - Closed: 2026-12-28T19:01:00Z

- sorrel_card_runner_fixes_sip: The card runner runs every card file and fails with one
  - Started: 2026-12-28T19:01:00Z
  - Limit: 180s
  - Test: exit=0 ms=7312 limit=30s python3 -m pytest -q -p no:cacheprovider tests/bdd/test_tool_fixes_bdd.py -k runner
  - Closed: 2026-12-28T19:01:08Z

- sdd_isolation_fixes_sip: SDD cards leave the checkout alone and wait for no input
  - Started: 2026-12-28T19:01:12Z
  - Limit: 180s
  - Test: exit=0 ms=446 limit=40s python3 -m pytest -q -p no:cacheprovider tests/bdd/test_tool_fixes_bdd.py -k cards_leave or temporary_directory or no_input or bare_file
  - Closed: 2026-12-28T19:01:13Z

- sorrel_sip_procedure_docs_sip: Document the timed sip procedure where an agent will find it
  - Started: 2026-12-28T19:01:19Z
  - Limit: 600s
  - Test: exit=0 ms=40 limit=20s sh -c ./test_tui_core >/dev/null && ./sorrel sip --help | grep -q "stop REASON"
  - Closed: 2026-12-28T19:01:40Z

- sdd_structure_score_sip: The added code keeps the structural score at zero violations
  - Started: 2026-12-28T19:01:40Z
  - Limit: 300s
  - Test: exit=1 ms=9395 limit=20s sh -c ./glia score > ../score.out; grep "violations\|unused" ../score.out; grep -q "^total_restrictions_violations = 0" ../score.out
  - Test: exit=0 ms=9392 limit=20s sh -c ./glia score > ../score.out; grep "violations\|unused" ../score.out; grep -q "^total_restrictions_violations = 0" ../score.out
  - Test: exit=0 ms=5090 limit=20s python3 -m pytest tests/bdd/test_sip_time_bdd.py -q -p no:cacheprovider
  - Closed: 2026-12-28T19:02:22Z

- sdd_suite_passes_sip: run_sdd_suite.sh passes from a clean checkout
  - Started: 2026-12-28T19:02:22Z
  - Limit: 600s
  - Test: exit=0 ms=68773 limit=180s sh -c cd ../suite3 && cmake -S . -B build > ../suite3.build && cmake --build build -j32 >> ../suite3.build 2>&1
  - Test: exit=0 ms=34298 limit=120s sh -c cd ../suite3 && bash tests/sdd/run_sdd_suite.sh > ../suite3.log 2>&1; rc=$?; grep 'facts_mismatched\|runner_failures\|runner_cards_executed\|SUITE PASSED\|FACT_MISMATCH' ../suite3.log; exit $rc
  - Closed: 2026-12-28T19:04:21Z

- sorrel_sip_windows_limit_sip: The sip time limit works in sorrel.exe
  - Started: 2026-12-28T19:04:21Z
  - Limit: 360s
  - Test: exit=0 ms=18647 limit=180s sh -c cmake --build ../win -j24 --target glia >> ../win3.log 2>&1
  - Test: exit=4 ms=2195 limit=60s bash ../winsip.sh
  - Test: exit=5 ms=3982 limit=60s bash ../winsip.sh
  - Test: exit=0 ms=4128 limit=60s bash ../winsip.sh
  - Closed: 2026-12-28T19:05:05Z

- glia_delivery_regression_sip: The existing suites pass once, before delivery
  - Started: 2026-12-28T19:05:12Z
  - Limit: 480s
  - Test: exit=0 ms=14382 limit=120s sh -c cd ../final3 && make -j32 all > ../final3.build 2>&1
  - Test: exit=0 ms=4389 limit=90s sh -c cd ../final3 && for t in VisionLintTest test_qtl test_rules test_workflow test_core_modules test_tui_core test_tui_utils test_remove_binaries; do ./$t > ../final3.$t 2>&1 || { echo FAILED $t; exit 1; }; done; echo 8 unit binaries passed; python3 -B -m unittest discover tests/e2e/ > ../final3.e2e 2>&1 || exit 1; tail -1 ../final3.e2e
  - Test: exit=0 ms=40837 limit=120s sh -c cd ../final3 && python3 -m pytest tests/bdd -q -n 16 -p no:cacheprovider > ../final3.bdd 2>&1; rc=$?; tail -4 ../final3.bdd | cut -c1-180; exit $rc
  - Closed: 2026-12-28T19:06:24Z

- sdd_pruner_card_sip: The pruner card measures scripts/pruner.py itself
  - Started: 2026-12-28T19:08:06Z
  - Limit: 600s
  - Test: exit=1 ms=1187 limit=30s ../cardbin/sdd_pruner
  - Test: exit=0 ms=1146 limit=30s ../cardbin/sdd_pruner
  - Test: exit=0 ms=11008 limit=30s bash pruner_check.sh
  - Test: exit=0 ms=10619 limit=20s sh -c ./test_tui_core > /dev/null && ../cardbin/sdd_pruner > /dev/null && ./glia score | grep -q "^total_restrictions_violations = 0"
  - Closed: 2026-12-28T19:10:58Z

- glia_version_flag_sip: glia --version prints the version and exits, as sorrel does
  - Started: 2026-12-28T19:10:58Z
  - Limit: 300s
  - Test: exit=1 ms=5737 limit=30s python3 -m pytest tests/bdd/test_version_bdd.py -q -n 7 -p no:cacheprovider --tb=no
  - Test: exit=0 ms=1982 limit=30s sh -c python3 -m pytest tests/bdd/test_version_bdd.py tests/bdd/test_tool_fixes_bdd.py tests/bdd/test_help_bdd.py -q -n 8 -p no:cacheprovider -k 'version or option_alone or help' | tail -1 > ../version.out; cat ../version.out; grep -q passed ../version.out && ! grep -q failed ../version.out && ./test_tui_core > /dev/null
  - Test: exit=0 ms=9597 limit=20s sh -c ./glia score > ../score.out; grep -q "^total_restrictions_violations = 0" ../score.out && ./glia --version && ./sorrel --version
  - Closed: 2026-12-28T19:12:00Z

- glia_pruner_version_delivery_sip: The suites pass once with both fixes, before delivery
  - Started: 2026-12-28T19:12:00Z
  - Limit: 480s
  - Test: exit=0 ms=13886 limit=120s sh -c cd ../final4 && make -j32 all > ../final4.build 2>&1
  - Test: exit=0 ms=44781 limit=120s sh -c cd ../final4 && for t in VisionLintTest test_qtl test_rules test_workflow test_core_modules test_tui_core test_tui_utils test_remove_binaries; do ./$t > ../final4.$t 2>&1 || { echo FAILED $t; exit 1; }; done; echo 8 unit binaries passed; python3 -B -m unittest discover tests/e2e/ > ../final4.e2e 2>&1 || exit 1; grep '^Ran' ../final4.e2e; python3 -m pytest tests/bdd -q -n 16 -p no:cacheprovider > ../final4.bdd 2>&1; rc=$?; tail -3 ../final4.bdd | cut -c1-160; exit $rc
  - Test: exit=0 ms=104518 limit=180s sh -c cd ../final4 && cmake -S . -B build > ../final4.cm && cmake --build build -j32 >> ../final4.cm 2>&1 && bash tests/sdd/run_sdd_suite.sh > ../final4.sdd 2>&1; rc=$?; grep 'facts_mismatched\|^pruner_\|runner_failures\|SUITE PASSED\|FACT_MISMATCH' ../final4.sdd; exit $rc
  - Closed: 2026-12-28T19:14:56Z

- [x] glia_prune_ethics_guard_sip: glia prune archives a repository named critical-core. scripts/pruner.py blocks it, and the two have to agree.
- [x] glia_prune_exact_dependency_sip: glia prune takes api for a dependency when a manifest names fastapi. RESTRICTIONS.md limits dependencies to exact names.
- [x] glia_prune_archive_collision_sip: glia prune stops with a fatal error part-way when the archive has the name already.
- [x] load_config_list_hyphen_sip: scripts/utils.py load_config reads the list item "how-to" as "howto".
- [x] pruning_config_decision_sip: Owner: config.yaml has no pruning section, so scripts/pruner.py keeps every repository. Choose weights and thresholds before adding one, as it then archives.

- gitignore_stray_log_sip: A quantaglia.log in any directory is ignored, except the tracked one
  - Started: 2026-12-28T19:15:29Z
  - Limit: 120s
  - Test: exit=0 ms=20 limit=15s sh -c git check-ignore -q --no-index tests/e2e/quantaglia.log && git check-ignore -q --no-index quantaglia.log && ! git check-ignore -q --no-index scripts/app/quantaglia.log && [ -z "$(git ls-files -ci --exclude-per-directory=.gitignore)" ]
  - Closed: 2026-12-28T19:15:29Z

- glia_prune_ethics_guard_sip: glia prune never archives or removes a critical or protected repository
  - Started: 2026-12-28T19:18:22Z
  - Limit: 300s
  - Test: exit=1 ms=301 limit=20s python3 -m pytest tests/bdd/test_prune_bdd.py -q -p no:cacheprovider --tb=no
  - Test: exit=0 ms=402 limit=20s sh -c python3 -m pytest tests/bdd/test_prune_bdd.py -q -p no:cacheprovider && ./test_core_modules > /dev/null
  - Closed: 2026-12-28T19:18:51Z

- glia_prune_exact_dependency_sip: A dependency is a repository that another one's manifest names exactly
  - Started: 2026-12-28T19:18:51Z
  - Limit: 300s
  - Test: exit=1 ms=1690 limit=20s python3 -m pytest tests/bdd/test_prune_bdd.py -q -p no:cacheprovider --tb=no -k dependency
  - Test: exit=0 ms=402 limit=20s python3 -m pytest tests/bdd/test_prune_bdd.py -q -p no:cacheprovider -k dependency
  - Closed: 2026-12-28T19:19:18Z

- glia_prune_archive_collision_sip: A taken archive name is reported and the rest is still pruned
  - Started: 2026-12-28T19:19:18Z
  - Limit: 300s
  - Test: exit=1 ms=362 limit=20s python3 -m pytest tests/bdd/test_prune_bdd.py -q -p no:cacheprovider --tb=no -k taken_archive
  - Test: exit=0 ms=344 limit=20s python3 -m pytest tests/bdd/test_prune_bdd.py -q -p no:cacheprovider -k taken_archive
  - Closed: 2026-12-28T19:19:49Z

- archive_limit_ten_years_sip: This repository archives at 10 years, in glia prune and scripts/pruner.py
  - Started: 2026-12-28T19:19:49Z
  - Limit: 480s
  - Test: exit=1 ms=705 limit=30s python3 -m pytest tests/bdd/test_prune_bdd.py -q -p no:cacheprovider --tb=no -k ten_years or number_of_days or shows_the_limit or still_a_year
  - Test: exit=0 ms=1128 limit=30s python3 -m pytest tests/bdd/test_prune_bdd.py -q -p no:cacheprovider --tb=short -k ten_years or number_of_days or shows_the_limit or still_a_year
  - Test: exit=0 ms=9759 limit=30s bash ../readers.sh
  - Closed: 2026-12-28T19:21:28Z

- glia_prune_delivery_sip: The suites pass once with the prune fixes and the limit, before delivery
  - Started: 2026-12-28T19:21:28Z
  - Limit: 540s
  - Test: exit=0 ms=13881 limit=120s sh -c cd ../final5 && make -j32 all > ../final5.build 2>&1
  - Test: exit=0 ms=44237 limit=120s sh -c cd ../final5 && for t in VisionLintTest test_qtl test_rules test_workflow test_core_modules test_tui_core test_tui_utils test_remove_binaries; do ./$t > ../final5.$t 2>&1 || { echo FAILED $t; exit 1; }; done; echo 8 unit binaries passed; python3 -B -m unittest discover tests/e2e/ > ../final5.e2e 2>&1 || exit 1; grep "^Ran" ../final5.e2e; python3 -m pytest tests/bdd -q -n 16 -p no:cacheprovider > ../final5.bdd 2>&1; rc=$?; tail -3 ../final5.bdd | cut -c1-160; exit $rc
  - Test: exit=0 ms=102177 limit=180s sh -c cd ../final5 && cmake -S . -B build > ../final5.cm && cmake --build build -j32 >> ../final5.cm 2>&1 && bash tests/sdd/run_sdd_suite.sh > ../final5.sdd 2>&1; rc=$?; grep "facts_mismatched\|^pruner_decisions\|^pruner_guards\|SUITE PASSED\|FACT_MISMATCH" ../final5.sdd; exit $rc
  - Closed: 2026-12-28T19:24:18Z

- [x] glia_prune_ethics_guard_sip, glia_prune_exact_dependency_sip, glia_prune_archive_collision_sip: checked out, with their times.
- [x] pruning_config_decision_sip: Owner chose an archive limit of 10 years for this repository. Checked out as archive_limit_ten_years_sip.
- [x] prune_unknown_option_sip: glia prune --dryrun (mistyped) is taken for a real prune and archives. An unknown option has to be refused.
- [x] prune_activity_age_sip: an entry's age is the time of its directory, which rewriting a file in it doesn't change, so glia prune archives an entry that was just updated if the directory is past the limit.

- dry_run_options_sip: A mistyped dry run is refused and changes nothing
  - Started: 2026-12-28T19:26:52Z
  - Limit: 360s
  - Test: exit=1 ms=544 limit=20s python3 -m pytest tests/bdd/test_prune_bdd.py -q -p no:cacheprovider --tb=no -k dry_run
  - Test: exit=0 ms=563 limit=20s python3 -m pytest tests/bdd/test_prune_bdd.py tests/bdd/test_cli_fixes_bdd.py -q -p no:cacheprovider --tb=short -k dry_run
  - Closed: 2026-12-28T19:27:23Z

- prune_file_date_age_sip: A repository's age is the date of its most recently changed file
  - Started: 2026-12-28T19:27:23Z
  - Limit: 480s
  - Test: exit=1 ms=2515 limit=20s python3 -m pytest tests/bdd/test_prune_bdd.py -q -p no:cacheprovider --tb=no -k most_recent_file or link_to_a_recent
  - Test: exit=0 ms=3843 limit=30s sh -c python3 -m pytest tests/bdd/test_prune_bdd.py -q -p no:cacheprovider --tb=short > ../age.out; rc=$?; tail -5 ../age.out; [ $rc = 0 ] && ../cardbin/sdd_pruner
  - Closed: 2026-12-28T19:28:21Z

- config_reader_fixes_sip: The Python configuration readers read what the file says
  - Started: 2026-12-28T19:28:21Z
  - Limit: 540s
  - Test: exit=1 ms=301 limit=20s python3 -B -m pytest tests/bdd/test_config_reader_bdd.py -q -p no:cacheprovider --tb=no
  - Test: exit=0 ms=285 limit=20s python3 -B -m pytest tests/bdd/test_config_reader_bdd.py -q -p no:cacheprovider --tb=short
  - Test: exit=0 ms=321 limit=20s python3 -B -m pytest tests/bdd/test_config_reader_bdd.py -q -p no:cacheprovider --tb=short
  - Closed: 2026-12-28T19:29:39Z

- config_settings_callers_sip: The scripts act on what the reader reads: false is off, and top-level settings count
  - Started: 2026-12-28T19:29:39Z
  - Limit: 360s
  - Test: exit=1 ms=604 limit=30s python3 -B -m pytest tests/bdd/test_config_reader_bdd.py -q -p no:cacheprovider --tb=no -k only_if or off_in_this or top_level_settings
  - Test: exit=0 ms=2217 limit=30s python3 -B -m pytest tests/bdd/test_config_reader_bdd.py tests/bdd/test_prune_bdd.py -q -p no:cacheprovider --tb=short -k only_if or off_in_this or top_level_settings or cache_that or ten_years or number_of_days
  - Closed: 2026-12-28T19:30:33Z

- config_cpp_reader_fixes_sip: glia's reader takes a byte-order mark, quotes before comments, and lists
  - Started: 2026-12-28T19:30:33Z
  - Limit: 360s
  - Test: exit=1 ms=644 limit=30s python3 -B -m pytest tests/bdd/test_config_reader_bdd.py -q -p no:cacheprovider --tb=no -k glia_reads or cannot_be_read or same_quotes
  - Test: exit=0 ms=3853 limit=30s sh -c python3 -B -m pytest tests/bdd/test_config_reader_bdd.py tests/bdd/test_prune_bdd.py -q -p no:cacheprovider --tb=short > ../reader.out; rc=$?; tail -14 ../reader.out; [ $rc = 0 ] && ./test_tui_core > /dev/null 2>&1 && ./VisionLintTest > /dev/null 2>&1
  - Closed: 2026-12-28T19:32:00Z

- prune_and_readers_delivery_sip: The suites pass once with these fixes, before delivery
  - Started: 2026-12-28T19:32:01Z
  - Limit: 600s
  - Test: exit=0 ms=14474 limit=120s sh -c cd ../final6 && make -j32 all > ../final6.build 2>&1
  - Test: exit=1 ms=84847 limit=120s sh -c cd ../final6 && for t in VisionLintTest test_qtl test_rules test_workflow test_core_modules test_tui_core test_tui_utils test_remove_binaries; do ./$t > ../final6.$t 2>&1 || { echo FAILED $t; exit 1; }; done; echo 8 unit binaries passed; python3 -B -m unittest discover tests/e2e/ > ../final6.e2e 2>&1 || { tail ../final6.e2e; exit 1; }; grep "^Ran" ../final6.e2e; python3 -m pytest tests/bdd -q -n 16 -p no:cacheprovider > ../final6.bdd 2>&1; rc=$?; tail -3 ../final6.bdd | cut -c1-170; [ $rc = 0 ] || exit $rc; for f in tests/bdd/*.sh; do GLIA_BIN=$PWD/glia SORREL_BIN=$PWD/sorrel timeout 40 bash $f > ../final6.sh.out 2>&1 || { echo FAILED $f; exit 1; }; done; echo shell scenarios passed
  - Test: exit=0 ms=529 limit=60s sh -c cd ../final6 && for f in test_custom_config test_max_repos test_no_target_files; do bash tests/bdd/$f.sh > ../final6.$f 2>&1 || { echo FAILED $f; exit 1; }; done; echo the three script scenarios passed
  - Test: exit=0 ms=108631 limit=180s sh -c cd ../final6 && cmake -S . -B build > ../final6.cm && cmake --build build -j32 >> ../final6.cm 2>&1 && bash tests/sdd/run_sdd_suite.sh > ../final6.sdd 2>&1; rc=$?; grep "facts_mismatched\|^pruner_decisions\|^pruner_guards\|^pruner_file\|SUITE PASSED\|FACT_MISMATCH" ../final6.sdd; exit $rc
  - Test: exit=0 ms=19513 limit=120s sh -c cmake --build ../win -j24 --target glia > ../win6.log 2>&1 && bash ../winprune.sh
  - Closed: 2026-12-28T19:36:14Z

- [x] prune_unknown_option_sip: checked out as dry_run_options_sip.
- [x] prune_activity_age_sip: Owner chose the file date. Checked out as prune_file_date_age_sip.
- [x] load_config_list_hyphen_sip: checked out as config_reader_fixes_sip, with config_settings_callers_sip and config_cpp_reader_fixes_sip for the other reader bugs.

- checkins_close_sip: Close the two old checkins on measured evidence
  - Started: 2026-12-28T19:39:42Z
  - Limit: 480s
  - Test: exit=0 ms=112082 limit=240s bash ../closecheck.sh
  - Closed: 2026-12-28T19:42:26Z

- changelog_release_notes_sip: The changelog says what changed in all of this work, truthfully
  - Started: 2026-12-28T19:42:26Z
  - Limit: 420s
  - Test: exit=0 ms=9775 limit=30s bash ../clcheck.sh
  - Closed: 2026-12-28T19:43:24Z

- readme_latest_features_sip: The README describes the latest features, and what it says runs
  - Started: 2026-12-28T19:43:24Z
  - Limit: 600s
  - Test: exit=0 ms=363 limit=30s python3 ../readmecheck.py
  - Closed: 2026-12-28T19:47:01Z

- readme_screenshots_sip: The README shows Sips, VisionLint and Update Local, from a build on demo data
  - Started: 2026-12-28T19:47:06Z
  - Limit: 600s
  - Test: exit=0 ms=10214 limit=30s bash ../shotcheck.sh
  - Closed: 2026-12-28T19:48:35Z

- readme_install_steps_sip: The install steps and screenshot command of the README work from a clean clone
  - Started: 2026-12-28T19:48:46Z
  - Limit: 480s
  - Test: exit=0 ms=184703 limit=240s bash ../installcheck.sh
  - Closed: 2026-12-28T19:51:58Z

- [ ] changelog_plain_mode_sip: the Changelog page in plain and scripted mode prints only the first 40 lines of CHANGELOG.md, so most of the Unreleased section isn't shown there.
- [ ] annotate_keeps_result_sip: glia annotate discards the tags and headings it finds, and reports success. The README says so until it is fixed.
- [ ] design_doc_test_paths_sip: docs/glia_design.odt still names tests/sorrel, which is part of tests/sdd now.

- readme_changelog_delivery_sip: Every suite passes on a clean clone before delivery
  - Started: 2026-12-28T19:52:14Z
  - Limit: 720s
  - Test: exit=0 ms=214915 limit=480s bash ../regress7.sh
  - Closed: 2026-12-28T19:55:54Z

- update_local_symlinks_sip: Update Local commits in a repository with core.symlinks=false, leaving the links it can't write and naming them
  - Started: 2026-12-29T20:54:09Z
  - Limit: 900s
  - Test: exit=0 ms=644 limit=60s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/symcheck.sh
  - Closed: 2026-12-29T20:55:32Z

- update_local_case_sip: Update Local commits in a repository with core.ignorecase=true, leaving files renamed only in letter case and naming them
  - Started: 2026-12-29T20:55:44Z
  - Limit: 900s
  - Test: exit=0 ms=663 limit=60s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/casecheck.sh
  - Closed: 2026-12-29T20:56:53Z

- install_ps1_generator_sip: install.ps1 configures with a generator that works first, so Windows builds no longer show CMake's EnableLanguage error
  - Started: 2026-12-29T20:57:28Z
  - Limit: 900s
  - Test: exit=9 ms=967 limit=90s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/gencheck.sh
  - Test: exit=0 ms=2362 limit=90s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/gencheck.sh
  - Test: exit=0 ms=2000 limit=90s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/gencheck.sh
  - Closed: 2026-12-29T20:58:11Z

- tissdb_client_sip: glia talks to a TissDB server: health, databases, collections, documents and queries, with any text kept exactly
  - Started: 2026-12-29T21:00:56Z
  - Limit: 2400s
  - Test: exit=1 ms=4671 limit=240s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/clientcheck.sh
  - Test: exit=0 ms=2297 limit=240s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/clientcheck.sh
  - Closed: 2026-12-29T21:03:44Z

- tissdb_store_sip: The data directory goes into TissDB collections and back, and through a SQL backup, byte for byte
  - Started: 2026-12-29T21:05:44Z
  - Limit: 1800s
  - Test: exit=0 ms=5316 limit=240s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/storecheck.sh
  - Closed: 2026-12-29T21:06:01Z

- tissdb_service_sip: glia keeps the TissDB plugin's settings, and starts its server in the background and stops it
  - Started: 2026-12-29T21:06:14Z
  - Limit: 1800s
  - Test: exit=0 ms=503 limit=240s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/servicecheck.sh
  - Closed: 2026-12-29T21:07:55Z

- tissdb_reads_sip: With the TissDB plugin on, glia reads the data directory's files from the database, and says so when it can't
  - Started: 2026-12-29T21:08:04Z
  - Limit: 2400s
  - Test: exit=0 ms=2436 limit=120s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/readcheck.sh
  - Test: exit=0 ms=2335 limit=120s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/readcheck.sh
  - Closed: 2026-12-29T21:11:03Z

- tissdb_install_sip: glia tissdb on installs TissDB from a local checkout or the repository on the port given, moves data/ into it, and advises each step; off exports it back with a SQL backup; on again asks to restore or reinstall
  - Started: 2026-12-29T21:11:28Z
  - Limit: 3600s
  - Test: exit=20 ms=74302 limit=570s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/installcheck2.sh
  - Test: exit=33 ms=75206 limit=570s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/installcheck2.sh
  - Test: exit=0 ms=76208 limit=570s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/installcheck2.sh
  - Closed: 2026-12-29T21:19:12Z

- tissdb_plugins_page_sip: File > Plugins lists the TissDB plugin; turning it on or off there runs the installer or the export, advising each step
  - Started: 2026-12-29T21:19:16Z
  - Limit: 2400s
  - Test: exit=1 ms=21973 limit=400s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/pagecheck.sh
  - Test: exit=124 ms=400016 limit=400s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/pagecheck.sh
  - Closed: 2026-12-29T21:30:13Z

- tissdb_dashboard_install_sip: From File > Plugins, TissDB is installed, turned off with its export, and restored, without a message that waits in the middle of the steps
  - Started: 2026-12-29T21:33:11Z
  - Limit: 1200s
  - Test: exit=0 ms=14738 limit=300s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/pagecheck.sh
  - Closed: 2026-12-29T21:33:30Z

- tissdb_catalogs_sip: The Plugins page's TissDB texts and Update Local's two new reasons are in every language's catalog
  - Started: 2026-12-29T21:33:56Z
  - Limit: 900s
  - Test: exit=0 ms=8634 limit=240s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/catalogcheck.sh
  - Closed: 2026-12-29T21:34:08Z

- tissdb_windows_build_sip: The TissDB plugin's sockets and processes build for Windows without warnings, and glia.exe tissdb runs
  - Started: 2026-12-29T21:34:18Z
  - Limit: 1200s
  - Test: exit=12 ms=40058 limit=500s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/wincheck.sh
  - Test: exit=0 ms=4710 limit=500s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/wincheck.sh
  - Closed: 2026-12-29T21:35:31Z

- tissdb_docs_sip: The README, the command reference and the changelog describe the TissDB plugin, glia tissdb, and the Update Local and Windows build fixes
  - Started: 2026-12-29T21:35:41Z
  - Limit: 1200s
  - Test: exit=10 ms=179320 limit=400s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/doccheck.sh
  - Test: exit=11 ms=584 limit=400s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/doccheck.sh
  - Test: exit=12 ms=389 limit=400s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/doccheck.sh
  - Closed: 2026-12-29T21:41:23Z

- tissdb_docs_commands_sip: glia --help lists tissdb, and the documented glia tissdb lines are taken as the command reference says
  - Started: 2026-12-29T21:41:28Z
  - Limit: 600s
  - Test: exit=0 ms=422 limit=400s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/doccheck.sh
  - Closed: 2026-12-29T21:41:31Z

- delivery_regression_sip: Every suite passes on a clean copy before delivery
  - Started: 2026-12-29T21:42:00Z
  - Limit: 3600s
  - Test: exit=1 ms=414818 limit=3300s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/regress_final.sh
  - Closed: 2026-12-29T21:53:24Z

- tissdb_records_sip: Each file of the data directory is kept as records in tables of its kind (tasks, bypasses, commands, translations, settings, lines, XML nodes), and the files are made again from them
  - Started: 2026-12-29T21:53:26Z
  - Limit: 3600s
  - Test: exit=1 ms=6893 limit=240s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/recordscheck.sh
  - Test: exit=0 ms=6591 limit=240s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/recordscheck.sh
  - Closed: 2026-12-29T22:02:45Z

- tissdb_record_reads_sip: With the plugin on, glia qtl reads tasks from the qtl tables and the rule checks read bypasses from the bypasses table
  - Started: 2026-12-29T22:03:09Z
  - Limit: 1800s
  - Test: exit=0 ms=9405 limit=180s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/readcheck2.sh
  - Closed: 2026-12-29T22:03:21Z

- tissdb_records_flows_sip: Install, turn off, restore and reinstall work with records, from glia tissdb and from File > Plugins; a record changed in TissDB reaches the file
  - Started: 2026-12-29T22:03:39Z
  - Limit: 2400s
  - Test: exit=0 ms=100463 limit=500s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/flowscheck.sh
  - Closed: 2026-12-29T22:05:33Z

- tissdb_records_docs_sip: The README, the command reference and the changelog say that the data is kept as records, in which tables
  - Started: 2026-12-29T22:05:37Z
  - Limit: 1200s
  - Test: exit=0 ms=45128 limit=400s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/doccheck.sh
  - Closed: 2026-12-29T22:06:52Z

- delivery_records_regression_sip: Windows builds, and every suite passes on a clean copy, with the data kept as records
  - Started: 2026-12-29T22:07:29Z
  - Limit: 3600s
  - Test: exit=1 ms=479234 limit=3000s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/final.sh
  - Test: exit=0 ms=479228 limit=2869s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/final.sh
  - Closed: 2026-12-29T22:27:52Z

- windows_popup_scroll_sip: Long dialogs scroll on Windows: the dashboard uses the alternate screen, so the console gives glia the wheel; Home and End reach the ends, and the dialog says it scrolls
  - Started: 2026-12-29T22:34:52Z
  - Limit: 1800s
  - Test: exit=0 ms=68939 limit=500s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/scrollcheck.sh
  - Closed: 2026-12-29T22:36:48Z

- tissdb_patch_sip: tissdb.patch fixes TissDB's lost records after a restart, quoted texts read as times, and the 500 for deleting a missing database, and applies to the quanta_tissu checkout
  - Started: 2026-12-29T22:36:58Z
  - Limit: 1800s
  - Test: exit=0 ms=79205 limit=300s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/patchcheck.sh
  - Closed: 2026-12-29T22:40:01Z

- install_sh_tissdb_sip: sh install.sh --with-tissdb builds TissDB first, then glia, and turns the plugin on; again, it replaces the server without importing again; --uninstall exports first
  - Started: 2026-12-29T22:40:28Z
  - Limit: 3600s
  - Test: exit=0 ms=158812 limit=1200s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/installflagcheck.sh
  - Closed: 2026-12-29T22:45:04Z

- install_ps1_tissdb_sip: install.ps1 -WithTissdb does what install.sh --with-tissdb does: TissDB first, the plugin on, a second run that keeps the records, an uninstall that exports
  - Started: 2026-12-29T22:45:15Z
  - Limit: 3600s
  - Test: exit=0 ms=177781 limit=1200s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/installflagcheck_ps1.sh
  - Closed: 2026-12-29T22:49:20Z

- install_flag_docs_sip: The README, command reference and changelog describe --with-tissdb and -WithTissdb, glia tissdb restart, tissdb.patch, and scrolling long dialogs
  - Started: 2026-12-29T22:49:24Z
  - Limit: 1200s
  - Test: exit=0 ms=20283 limit=400s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/doccheck.sh
  - Closed: 2026-12-29T22:50:17Z

- delivery_install_flag_sip: Every suite passes on a clean copy, and Windows builds, with the install flag, restart and dialog scrolling
  - Started: 2026-12-29T22:50:23Z
  - Limit: 3600s
  - Test: exit=1 ms=444269 limit=3000s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/final.sh
  - Test: exit=0 ms=448839 limit=3000s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/final.sh
  - Closed: 2026-12-29T23:06:04Z

- app_records_sip: glia's own files are kept as records one file at a time: the Taskbox's tasks, command runs, state, workflow stages and tasks, settings and lines, each read, written, listed and removed by its path, with a revision
  - Started: 2026-12-29T23:08:51Z
  - Limit: 3600s
  - Test: exit=0 ms=7953 limit=240s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/recordscheck.sh
  - Closed: 2026-12-29T23:11:08Z

- app_files_layer_sip: With the plugin on, glia and sorrel read and write their own files through TissDB records: state, history, the Taskbox, plans, workflows and templates, configurations, macros, the plugin selection, the language and the audit ledger
  - Started: 2026-12-29T23:11:08Z
  - Limit: 3600s
  - Test: exit=40 ms=5598 limit=300s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/appcheck.sh
  - Test: exit=0 ms=5859 limit=300s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/appcheck.sh
  - Closed: 2026-12-29T23:15:33Z

- app_files_lifecycle_sip: Turning the plugin on imports glia's own files into records, turning it off writes them back to the disk, and restore brings them back
  - Started: 2026-12-29T23:15:47Z
  - Limit: 2700s
  - Test: exit=11 ms=2685 limit=300s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/lifecyclecheck.sh
  - Test: exit=0 ms=7404 limit=300s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/lifecyclecheck.sh
  - Closed: 2026-12-29T23:17:22Z

- app_files_docs_sip: The docs say which of glia's own files the plugin keeps as records, in which tables, and what stays on the disk; the new code keeps glia's rules
  - Started: 2026-12-29T23:17:32Z
  - Limit: 1800s
  - Test: exit=0 ms=42001 limit=400s bash /tmp/claude-1000/-home-me/6365f916-cf00-4047-acbe-fda5df0d6c9a/scratchpad/doccheck.sh
  - Closed: 2026-12-29T23:19:23Z

- delivery_app_files_sip: Every suite passes on a clean copy, Windows builds, and glia's own files go through TissDB and back
  - Started: 2026-12-29T23:19:33Z
  - Limit: 3600s
