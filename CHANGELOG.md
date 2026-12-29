# QuantaGlia Changelog

All notable changes to glia. Each release lists what was added, changed, made faster and fixed. The dashboard's Changelog page (7) shows this file, and a copy built into glia where there is none.

## Unreleased

### Added
- glia's own files in TissDB: while the plugin is on, glia and sorrel read and write the Taskbox's tasks, plans and task lists, workflows and templates, the command history, configurations, macros, the plugin selection, the language, and the repository's state.json and audit.ledger as records (taskbox_entries, command_runs, app_state, workflow_entries, yaml_settings and text_lines). rules.xml and plugins stay files. Turning the plugin on reads them in, turning it off writes them back, and each change refreshes a live backup.
- Installing TissDB with glia: install.sh --with-tissdb and install.ps1 -WithTissdb, with --tissdb-source, --tissdb-port and --tissdb-repository. TissDB is built first, then glia, and the plugin is turned on for the checkout being installed. Run again, the installer restarts TissDB with its records instead of importing the data directory again, and --uninstall exports the database first.
- glia tissdb restart: a backup, then the server stopped, a newer build put in its place, and started again with its records.
- tissdb.patch and docs/tissdb_bugs_encountered.md: fixes for TissDB's records lost on a restart, quoted texts read as times in SQL, and the 500 for deleting a database that isn't there, tried on a build of TissDB.
- Home and End go to the top and the end of a long dialog, and its bottom edge says that PgUp and PgDn scroll it.
- TissDB plugin, built into File > Plugins, and glia tissdb on, off and status. Turning it on installs TissDB: from a quanta_tissu checkout on this computer, or cloned from its repository, built, and started on the port given (9876 unless another is). The data directory is read into records of TissDB tables: a record for each task, symptom and remediation task of qtl.xml, each bypass, each command, param and list item of rules.xml, each translation, each setting, and each line of a log. While it is on, glia qtl reads its tasks and the rule checks their bypasses from those tables. Every step is listed before it starts and named as it is done.
- Turning the TissDB plugin off writes a SQL backup of the database to ~/.glia/tissdb/backups, makes the data directory's files again from the records, and stops the server. What records don't hold, such as comments and spacing, isn't kept. Turning it on again asks whether to restore a backup or to install it afresh.
- Sips panel ($) in the Work menu: the completed sips in sorrel_checkouts.md, with the completion time, time taken, observation, measurement and artifacts of each. It runs sorrel sips, which reads the ledger in each of the ways it has been written.
- Timed sips: sorrel sip start, test, done and stop put the start, completion time and duration of each sip in the checkins and checkouts. A test is stopped at its time limit along with what it started. A sip that fails 3 tests or runs out of its time (10 minutes unless given) takes no more tests and has to be split.
- VisionLint panel (@) in the Work menu: the errors and warnings of a build or test log, from visionlint --report, which changes nothing. Try Fixes asks first, then shows which of the alternatives build in copies of the project.
- Update Local on the Workspace (U), and glia update-local SOURCE LOCAL: mirrors a source directory, which needn't be a git repository, into a local repository. It replaces changed files, removes deleted ones, adds the rest and asks to commit. Nothing is pushed.
- Update Local safeguards: ignored files and untracked compiled binaries are left out, uncommitted local work is never written over, untracked local files are never removed, and removing over half of the tracked files asks again (--remove-many with --yes). The preview says if the branch is behind its upstream.
- pruning.age_threshold_days in config.yaml: the age at which glia prune, sorrel prune and scripts/pruner.py archive. It is 10 years (3653 days) in this repository, and a year where it isn't set. glia config shows it.
- glia --version and sorrel --version print the version and exit, without needing rules or writing files.
- Taskbox panel (J): tasks with time frames, in two panes. The list has a check box, the time frame and the length of each task. The timeline below draws each task as a bar, Gantt-style, with the current time marked.
- Taskbox bars have a handle at each end: drag one to make a task shorter or longer, or drag the bar to move it. The bar and the status bar show where it will go while you drag. [ ] < > { } do the same from the keyboard.
- Taskbox time units: minutes, hours or days. The unit sets how far tasks move, how long an added task is, and the scale of the timeline. Drags snap to 1 minute, 15 minutes or 1 hour, and a task of an hour or less is shortened by 15-minute steps.
- Taskbox zoom: + and - show less or more time on the timeline, and 0 fits it to the tasks.
- Overdue tasks: an open task past its end is drawn red, with a hatched bar up to the current time (shaded in the monochrome theme), tagged "over 25m", and sends one warning to Notifications on whichever page is open.
- Taskbox commands for scripts: add, done, text, at, len, start, end, move, unit and del. Tasks are kept in ~/.glia/workflow/taskbox.tasks.
- Workflows panel (Z): select the main workflow or a repository template, and add, change, move and remove its stages and tasks. Changes are saved at once: the main workflow to ~/.glia/workflow.conf, and a template to ~/.glia/templates/NAME.conf. A built-in template can be restored, and templates of your own copied or started blank.
- Workflow tasks to the Taskbox: + at the end of a task's or stage's row, t for the selection, a right-click menu, A for the whole template, and totaskbox:STAGE[:N] in scripts. Rows already in the Taskbox show a check mark, and each added task says which template and stage it came from. The Taskbox's From Workflows button (f) opens the Workflows.
- Plan text to the Taskbox: select text by dragging or with Shift and the arrows, then right-click it (or press Shift+F10 or the Menu key) and pick Add to Taskbox, or Add Each Line. t adds the selection or the current line, and task:N-M and tasks:N-M do it in scripts.
- Dragging and right-clicking in the terminal, including the Windows console.
- File > Quit, as well as Session > Quit.
- sorrel_test runs one part of a card by name, such as dynamic_command or config_serialization, and a bypass can skip a part.
- The interface text of all of the above in Spanish, French, German, Chinese and Japanese.
- This changelog.
- scripts/make_screenshots.py, which makes the README's screenshots again from a build, on demo data.

### Changed
- Upgrading: build or install again. That updates ~/.glia/rules.xml, which has update-local, and installs sorrel and visionlint beside glia, as the panels run them. An older installed glia ignores the archive limit and the prune safeguards.
- Pruning age: a repository is as old as its most recently changed file, leaving out .git and links, rather than as its directory. A copy that doesn't keep file dates therefore counts as recent.
- glia prune takes --dry-run and nothing else, and exits 1 for anything more, such as a mistyped --dryrun. It exits 5 if an entry had to be left, as when the archive has that name already.
- An option given alone, such as glia --bogus, is an error in glia and sorrel rather than opening the dashboard.
- sorrel prints what a command did, as glia does, takes its command settings from rules.xml, and reports a partial success with exit code 5 rather than as an error.
- The Python scripts follow config.yaml where they passed over it. In this repository quanta_glia.py extracts README, LICENSE and CONTRIBUTING (no longer ethics and usage), and the LLM steps are off, as enabled: false says.
- quanta_glia.py and harvester.py refuse a repo_cache that is, or holds, the working directory or the knowledge base, as they empty it after a run.
- visionlint counts StartLine and EndLine in data/test_runs.csv from 1, as logs do, and runs without config.yaml and its yaml tables.
- The SORREL card runner exits 1 for a failed card, a mismatch or a violation.
- The tests are in tests/: test/ is now tests/unit, the Python tests that were in tests/unit are in tests/e2e, and tests/sorrel is part of tests/sdd. The SORREL card runner and its cards are built with CMake or make sorrel_cards.
- .gitignore lists what the builds and runs make, so that Update Local and git leave it out.
- The command history is kept in ~/.glia/command.history rather than in the directory glia runs in, where quick-commit left it behind as an untracked file.
- In plain and scripted output, the status line shows the latest notification on every page, as the terminal's status bar does.
- A full SDD run reports a missing fact file as FACTS_MISSING, and a malformed fact as FACT_INVALID with its line, rather than stopping.

### Performance
- glia qtl is about 100 times faster (35 s to 0.3 s): a symptom is prepared once rather than for each file, plain phrases are found as text, and files are read on every processor core. Its report is the same.
- test_qtl takes 0.6 s rather than 70 s, and sorrel_test 26 s rather than 130 s.
- The BDD suite can run in parallel with pytest-xdist (about 36 s rather than 142 s).

### Fixed
- Long dialogs, such as Update Local's list of files, didn't scroll with the mouse wheel on Windows: Windows Terminal and the console kept the wheel to scroll their own history. The dashboard is now drawn on the alternate screen there, which has none.
- Update Local no longer fails to commit with "The files changed after the update" in a repository that checks links out as files (core.symlinks=false, git for Windows' default). A link the update would change is left as it is and listed, and the other files are committed.
- Update Local no longer fails with "pathspec did not match" where case is ignored (core.ignorecase=true): a file renamed only in letter case is left as it is and listed.
- install.ps1 on Windows no longer shows CMake's "CMAKE_CXX_COMPILER not set, after EnableLanguage" error before building. It configures with Visual Studio only if that is installed, or else with Ninja or MinGW, and shows CMake's errors only if no generator works.
- Data loss: running the SDD cards removed a real audit.ledger. They run on a temporary copy with a home of their own, so they also leave no fixtures behind, can't collide with another run and wait for no input.
- Data loss: glia prune --dryrun, mistyped, did a real prune and archived.
- Data loss: glia prune archived critical and protected repositories. It never archives them, in any letter case.
- Security: visionlint wrote outside its copy of the project for a file name in a log such as ../../file.
- glia prune took part of a name for a dependency (api in fastapi) and stopped part-way at a name that the archive had. It takes exact names, and reports the taken name and goes on.
- scripts/pruner.py crashed with the configuration in its own documentation, and so had never pruned. It works, keeps dependencies and names that are taken in the archive, and a dry run makes no directory. Its SDD card runs the script itself rather than a copy of its logic.
- The Python configuration readers dropped hyphens from list items (how-to was howto), read enabled: false as on, and misread comments, quotes, inline lists and settings at the top of the file. harvester.py shares the one reader.
- The C++ configuration readers take a byte-order mark and a comment after a quoted value, and glia's takes lists. A limit that can't be read, such as in a UTF-16 file or without its colon, prunes nothing rather than standing for a year.
- visionlint edits the line that the log names, keeps line endings and the last line break, follows whole paths into the project, and no longer says that an alternative builds when it changed nothing.
- visionlint no longer takes file names such as error_object.cpp, options such as -Werror or counts such as 0 errors for findings, and reads colored logs. It no longer crashes on a very long line, a huge line number or a link to nowhere.
- sorrel no longer records a mistyped command as a failed one, and reports an exception rather than aborting.
- The SORREL card runner ran 3 of its 11 card files. It runs every one and checks every Results line.
- The SDD suite passes: agent_utils logs to a file name without a directory, ctest no longer waits for input, and make test in tests/sdd works.
- VisionLintTest: its fixtures were missing. data/config-test.yaml and the sample C++, Python and Java logs were added, and a test that read visionlint's own configuration uses the fixtures.
- visionlint reads quoted values in config.yaml, such as temp_base_dir, as glia does, rather than making a directory whose name starts with a quote.
- Three bypass entries for files that no longer exist were removed, and every SDD fact holds.
- The BDD suite passes: scenarios that expected older behavior were brought up to date.
- The length on a bar of a done task is shown again.
- When an agent changed the plan, with glia plan or another editor, the lines that the human had written were shown as the agent's (A). Only the lines the agent changes are the agent's now.

## v1.1.0
- Interactive terminal dashboard with mouse, keyboard focus, themes, and popups.
- Container Workspace panel with Docker setup, archive, patch, copy, push, and saved YAML config.
- Side-by-side Diff viewer supporting both host and container files.
- Pruned directory scanning, hardened XML/config/state loaders, and real system checks.
- Persisted settings, real command history, analytics, configurable alerts, and bookmarks.

## v1.0.0
- Native C++17 CLI/TUI toolkit with XML-driven commands, SDD scoring, QTL, and workflow tooling.
