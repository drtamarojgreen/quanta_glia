#include "tui_core.h"
#include <ctime>
#include <iomanip>
#include <sstream>

namespace glia::app {

std::string timezoneLabel(bool useUtc) {
    if (useUtc) return "UTC";
    const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    const std::tm* local = std::localtime(&now);
    if (local) {
        std::ostringstream tz;
        tz << std::put_time(local, "%Z");
        if (!tz.str().empty()) return tz.str();
    }
    return "Local";
}

std::string formatTimestamp(std::chrono::system_clock::time_point when, bool absolute, bool useUtc) {
    if (!absolute) {
        const auto diff = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now() - when).count();
        if (diff < 5) return "just now";
        if (diff < 60) return std::to_string(diff) + "s ago";
        if (diff < 3600) return std::to_string(diff / 60) + " min ago";
        if (diff < 86400) return std::to_string(diff / 3600) + " hr ago";
        return std::to_string(diff / 86400) + "d ago";
    }
    const std::time_t t = std::chrono::system_clock::to_time_t(when);
    const std::tm* tmVal = useUtc ? std::gmtime(&t) : std::localtime(&t);
    std::ostringstream ss;
    if (tmVal) {
        ss << std::put_time(tmVal, "%Y-%m-%d %H:%M:%S");
        if (useUtc) ss << " UTC";
    }
    return ss.str();
}

std::vector<double> parseHealthHistory(const std::string& serialized) {
    std::vector<double> values;
    std::stringstream ss(serialized);
    std::string token;
    while (std::getline(ss, token, ',')) {
        if (token.empty()) continue;
        try {
            size_t pos = 0;
            const double val = std::stod(token, &pos);
            if (pos == token.size() && val >= 0.0 && val <= 1.0) values.push_back(val);
        } catch (const std::exception&) {
            continue;
        }
    }
    return values;
}

std::string serializeHealthHistory(const std::vector<double>& history) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(4);
    for (size_t i = 0; i < history.size(); ++i) {
        if (i > 0) out << ",";
        out << history[i];
    }
    return out.str();
}

std::vector<std::string> parseListState(const std::string& serialized) {
    std::vector<std::string> items;
    std::stringstream ss(serialized);
    std::string token;
    while (std::getline(ss, token, ',')) {
        if (!token.empty()) items.push_back(token);
    }
    return items;
}

std::string serializeListState(const std::vector<std::string>& items) {
    std::string out;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i > 0) out += ",";
        out += items[i];
    }
    return out;
}

// CHANGELOG.md, for a directory without one. test_tui_core checks that they are the same.
std::string builtInChangelog() {
    const std::string notes =
        "# QuantaGlia Changelog\n"
        "\n"
        "All notable changes to glia. Each release lists what was added, changed, made faster and fixed. The dashboard's Changelog page (7) shows this file, and a copy built into glia where there is none.\n"
        "\n"
        "## Unreleased\n"
        "\n"
        "### Added\n"
        "- glia's own files in TissDB: while the plugin is on, glia and sorrel read and write the Taskbox's tasks, plans and task lists, workflows and templates, the command history, configurations, macros, the plugin selection, the language, and the repository's state.json and audit.ledger as records (taskbox_entries, command_runs, app_state, workflow_entries, yaml_settings and text_lines). rules.xml and plugins stay files. Turning the plugin on reads them in, turning it off writes them back, and each change refreshes a live backup.\n"
        "- Installing TissDB with glia: install.sh --with-tissdb and install.ps1 -WithTissdb, with --tissdb-source, --tissdb-port and --tissdb-repository. TissDB is built first, then glia, and the plugin is turned on for the checkout being installed. Run again, the installer restarts TissDB with its records instead of importing the data directory again, and --uninstall exports the database first.\n"
        "- glia tissdb restart: a backup, then the server stopped, a newer build put in its place, and started again with its records.\n"
        "- tissdb.patch and docs/tissdb_bugs_encountered.md: fixes for TissDB's records lost on a restart, quoted texts read as times in SQL, and the 500 for deleting a database that isn't there, tried on a build of TissDB.\n"
        "- Home and End go to the top and the end of a long dialog, and its bottom edge says that PgUp and PgDn scroll it.\n"
        "- TissDB plugin, built into File > Plugins, and glia tissdb on, off and status. Turning it on installs TissDB: from a quanta_tissu checkout on this computer, or cloned from its repository, built, and started on the port given (9876 unless another is). The data directory is read into records of TissDB tables: a record for each task, symptom and remediation task of qtl.xml, each bypass, each command, param and list item of rules.xml, each translation, each setting, and each line of a log. While it is on, glia qtl reads its tasks and the rule checks their bypasses from those tables. Every step is listed before it starts and named as it is done.\n"
        "- Turning the TissDB plugin off writes a SQL backup of the database to ~/.glia/tissdb/backups, makes the data directory's files again from the records, and stops the server. What records don't hold, such as comments and spacing, isn't kept. Turning it on again asks whether to restore a backup or to install it afresh.\n"
        "- Sips panel ($) in the Work menu: the completed sips in sorrel_checkouts.md, with the completion time, time taken, observation, measurement and artifacts of each. It runs sorrel sips, which reads the ledger in each of the ways it has been written.\n"
        "- Timed sips: sorrel sip start, test, done and stop put the start, completion time and duration of each sip in the checkins and checkouts. A test is stopped at its time limit along with what it started. A sip that fails 3 tests or runs out of its time (10 minutes unless given) takes no more tests and has to be split.\n"
        "- VisionLint panel (@) in the Work menu: the errors and warnings of a build or test log, from visionlint --report, which changes nothing. Try Fixes asks first, then shows which of the alternatives build in copies of the project.\n"
        "- Update Local on the Workspace (U), and glia update-local SOURCE LOCAL: mirrors a source directory, which needn't be a git repository, into a local repository. It replaces changed files, removes deleted ones, adds the rest and asks to commit. Nothing is pushed.\n"
        "- Update Local safeguards: ignored files and untracked compiled binaries are left out, uncommitted local work is never written over, untracked local files are never removed, and removing over half of the tracked files asks again (--remove-many with --yes). The preview says if the branch is behind its upstream.\n"
        "- pruning.age_threshold_days in config.yaml: the age at which glia prune, sorrel prune and scripts/pruner.py archive. It is 10 years (3653 days) in this repository, and a year where it isn't set. glia config shows it.\n"
        "- glia --version and sorrel --version print the version and exit, without needing rules or writing files.\n"
        "- Taskbox panel (J): tasks with time frames, in two panes. The list has a check box, the time frame and the length of each task. The timeline below draws each task as a bar, Gantt-style, with the current time marked.\n"
        "- Taskbox bars have a handle at each end: drag one to make a task shorter or longer, or drag the bar to move it. The bar and the status bar show where it will go while you drag. [ ] < > { } do the same from the keyboard.\n"
        "- Taskbox time units: minutes, hours or days. The unit sets how far tasks move, how long an added task is, and the scale of the timeline. Drags snap to 1 minute, 15 minutes or 1 hour, and a task of an hour or less is shortened by 15-minute steps.\n"
        "- Taskbox zoom: + and - show less or more time on the timeline, and 0 fits it to the tasks.\n"
        "- Overdue tasks: an open task past its end is drawn red, with a hatched bar up to the current time (shaded in the monochrome theme), tagged \"over 25m\", and sends one warning to Notifications on whichever page is open.\n"
        "- Taskbox commands for scripts: add, done, text, at, len, start, end, move, unit and del. Tasks are kept in ~/.glia/workflow/taskbox.tasks.\n"
        "- Workflows panel (Z): select the main workflow or a repository template, and add, change, move and remove its stages and tasks. Changes are saved at once: the main workflow to ~/.glia/workflow.conf, and a template to ~/.glia/templates/NAME.conf. A built-in template can be restored, and templates of your own copied or started blank.\n"
        "- Workflow tasks to the Taskbox: + at the end of a task's or stage's row, t for the selection, a right-click menu, A for the whole template, and totaskbox:STAGE[:N] in scripts. Rows already in the Taskbox show a check mark, and each added task says which template and stage it came from. The Taskbox's From Workflows button (f) opens the Workflows.\n"
        "- Plan text to the Taskbox: select text by dragging or with Shift and the arrows, then right-click it (or press Shift+F10 or the Menu key) and pick Add to Taskbox, or Add Each Line. t adds the selection or the current line, and task:N-M and tasks:N-M do it in scripts.\n"
        "- Dragging and right-clicking in the terminal, including the Windows console.\n"
        "- File > Quit, as well as Session > Quit.\n"
        "- sorrel_test runs one part of a card by name, such as dynamic_command or config_serialization, and a bypass can skip a part.\n"
        "- The interface text of all of the above in Spanish, French, German, Chinese and Japanese.\n"
        "- This changelog.\n"
        "- scripts/make_screenshots.py, which makes the README's screenshots again from a build, on demo data.\n"
        "\n"
        "### Changed\n"
        "- Upgrading: build or install again. That updates ~/.glia/rules.xml, which has update-local, and installs sorrel and visionlint beside glia, as the panels run them. An older installed glia ignores the archive limit and the prune safeguards.\n"
        "- Pruning age: a repository is as old as its most recently changed file, leaving out .git and links, rather than as its directory. A copy that doesn't keep file dates therefore counts as recent.\n"
        "- glia prune takes --dry-run and nothing else, and exits 1 for anything more, such as a mistyped --dryrun. It exits 5 if an entry had to be left, as when the archive has that name already.\n"
        "- An option given alone, such as glia --bogus, is an error in glia and sorrel rather than opening the dashboard.\n"
        "- sorrel prints what a command did, as glia does, takes its command settings from rules.xml, and reports a partial success with exit code 5 rather than as an error.\n"
        "- The Python scripts follow config.yaml where they passed over it. In this repository quanta_glia.py extracts README, LICENSE and CONTRIBUTING (no longer ethics and usage), and the LLM steps are off, as enabled: false says.\n"
        "- quanta_glia.py and harvester.py refuse a repo_cache that is, or holds, the working directory or the knowledge base, as they empty it after a run.\n"
        "- visionlint counts StartLine and EndLine in data/test_runs.csv from 1, as logs do, and runs without config.yaml and its yaml tables.\n"
        "- The SORREL card runner exits 1 for a failed card, a mismatch or a violation.\n"
        "- The tests are in tests/: test/ is now tests/unit, the Python tests that were in tests/unit are in tests/e2e, and tests/sorrel is part of tests/sdd. The SORREL card runner and its cards are built with CMake or make sorrel_cards.\n"
        "- .gitignore lists what the builds and runs make, so that Update Local and git leave it out.\n"
        "- The command history is kept in ~/.glia/command.history rather than in the directory glia runs in, where quick-commit left it behind as an untracked file.\n"
        "- In plain and scripted output, the status line shows the latest notification on every page, as the terminal's status bar does.\n"
        "- A full SDD run reports a missing fact file as FACTS_MISSING, and a malformed fact as FACT_INVALID with its line, rather than stopping.\n"
        "\n"
        "### Performance\n"
        "- glia qtl is about 100 times faster (35 s to 0.3 s): a symptom is prepared once rather than for each file, plain phrases are found as text, and files are read on every processor core. Its report is the same.\n"
        "- test_qtl takes 0.6 s rather than 70 s, and sorrel_test 26 s rather than 130 s.\n"
        "- The BDD suite can run in parallel with pytest-xdist (about 36 s rather than 142 s).\n"
        "\n"
        "### Fixed\n"
        "- Long dialogs, such as Update Local's list of files, didn't scroll with the mouse wheel on Windows: Windows Terminal and the console kept the wheel to scroll their own history. The dashboard is now drawn on the alternate screen there, which has none.\n"
        "- Update Local no longer fails to commit with \"The files changed after the update\" in a repository that checks links out as files (core.symlinks=false, git for Windows' default). A link the update would change is left as it is and listed, and the other files are committed.\n"
        "- Update Local no longer fails with \"pathspec did not match\" where case is ignored (core.ignorecase=true): a file renamed only in letter case is left as it is and listed.\n"
        "- install.ps1 on Windows no longer shows CMake's \"CMAKE_CXX_COMPILER not set, after EnableLanguage\" error before building. It configures with Visual Studio only if that is installed, or else with Ninja or MinGW, and shows CMake's errors only if no generator works.\n"
        "- Data loss: running the SDD cards removed a real audit.ledger. They run on a temporary copy with a home of their own, so they also leave no fixtures behind, can't collide with another run and wait for no input.\n"
        "- Data loss: glia prune --dryrun, mistyped, did a real prune and archived.\n"
        "- Data loss: glia prune archived critical and protected repositories. It never archives them, in any letter case.\n"
        "- Security: visionlint wrote outside its copy of the project for a file name in a log such as ../../file.\n"
        "- glia prune took part of a name for a dependency (api in fastapi) and stopped part-way at a name that the archive had. It takes exact names, and reports the taken name and goes on.\n"
        "- scripts/pruner.py crashed with the configuration in its own documentation, and so had never pruned. It works, keeps dependencies and names that are taken in the archive, and a dry run makes no directory. Its SDD card runs the script itself rather than a copy of its logic.\n"
        "- The Python configuration readers dropped hyphens from list items (how-to was howto), read enabled: false as on, and misread comments, quotes, inline lists and settings at the top of the file. harvester.py shares the one reader.\n"
        "- The C++ configuration readers take a byte-order mark and a comment after a quoted value, and glia's takes lists. A limit that can't be read, such as in a UTF-16 file or without its colon, prunes nothing rather than standing for a year.\n"
        "- visionlint edits the line that the log names, keeps line endings and the last line break, follows whole paths into the project, and no longer says that an alternative builds when it changed nothing.\n"
        "- visionlint no longer takes file names such as error_object.cpp, options such as -Werror or counts such as 0 errors for findings, and reads colored logs. It no longer crashes on a very long line, a huge line number or a link to nowhere.\n"
        "- sorrel no longer records a mistyped command as a failed one, and reports an exception rather than aborting.\n"
        "- The SORREL card runner ran 3 of its 11 card files. It runs every one and checks every Results line.\n"
        "- The SDD suite passes: agent_utils logs to a file name without a directory, ctest no longer waits for input, and make test in tests/sdd works.\n"
        "- VisionLintTest: its fixtures were missing. data/config-test.yaml and the sample C++, Python and Java logs were added, and a test that read visionlint's own configuration uses the fixtures.\n"
        "- visionlint reads quoted values in config.yaml, such as temp_base_dir, as glia does, rather than making a directory whose name starts with a quote.\n"
        "- Three bypass entries for files that no longer exist were removed, and every SDD fact holds.\n"
        "- The BDD suite passes: scenarios that expected older behavior were brought up to date.\n"
        "- The length on a bar of a done task is shown again.\n"
        "- When an agent changed the plan, with glia plan or another editor, the lines that the human had written were shown as the agent's (A). Only the lines the agent changes are the agent's now.\n"
        "\n"
        "## v1.1.0\n"
        "- Interactive terminal dashboard with mouse, keyboard focus, themes, and popups.\n"
        "- Container Workspace panel with Docker setup, archive, patch, copy, push, and saved YAML config.\n"
        "- Side-by-side Diff viewer supporting both host and container files.\n"
        "- Pruned directory scanning, hardened XML/config/state loaders, and real system checks.\n"
        "- Persisted settings, real command history, analytics, configurable alerts, and bookmarks.\n"
        "\n"
        "## v1.0.0\n"
        "- Native C++17 CLI/TUI toolkit with XML-driven commands, SDD scoring, QTL, and workflow tooling.\n";
    return notes;
}

void UndoRedoManager::push(const std::string& state) {
    if (m_ptr < (int)m_stack.size() - 1) {
        m_stack.erase(m_stack.begin() + m_ptr + 1, m_stack.end());
    }
    m_stack.push_back(state);
    m_ptr++;
}

std::string UndoRedoManager::undo() {
    return (m_ptr > 0) ? m_stack[--m_ptr] : "";
}

std::string UndoRedoManager::redo() {
    return (m_ptr < (int)m_stack.size() - 1) ? m_stack[++m_ptr] : "";
}

void NotificationCenter::add(const std::string& msg, const std::string& sev) {
    m_history.push_back({msg, sev, std::chrono::system_clock::now()});
    if (m_history.size() > 50) m_history.pop_front();
}

void MacroRecorder::start() {
    m_active = true;
    m_macro.clear();
}

void MacroRecorder::stop() {
    m_active = false;
}

bool MacroRecorder::isActive() const {
    const bool active = m_active;
    return active;
}

void MacroRecorder::record(const std::string& cmd) {
    if (m_active) m_macro.push_back(cmd);
}

}
