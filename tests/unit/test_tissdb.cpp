// glia's TissDB client against a running TissDB server, whose port is in TISSDB_PORT.
// Prints one measurement per line, and exits 1 at the first that is wrong.
#include "util/json_value.h"
#include "util/tissdb_client.h"
#include "util/tissdb_store.h"
#include "util/tissdb_service.h"
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

using namespace glia::util;

namespace {
int g_checks = 0;

void check(bool holds, const std::string& what) {
    ++g_checks;
    if (holds) return;
    std::cout << "tissdb_check_failed = " << g_checks << "  # " << what << std::endl;
    std::exit(1);
}

void testJson() {
    const std::string tricky = "<a b=\"1\">\n\t\\ \x01 caf\xC3\xA9 \xE4\xB8\xAD \xF0\x9F\x98\x80</a>";
    json::Value value;
    check(json::parse("{\"t\": " + json::quote(tricky) + ", \"n\": [1, -2.5e3, true, null]}", value).empty(), "json_roundtrip_parses");
    check(value.string("t") == tricky, "json_roundtrip_exact");
    check(value.find("n") && value.find("n")->items.size() == 4, "json_array_items");
    check(json::parse("{\"a\": \"\\u00e9\\ud83d\\ude00\"}", value).empty() && value.string("a") == "\xC3\xA9\xF0\x9F\x98\x80", "json_unicode_escapes");
    check(!json::parse("{\"a\": }", value).empty(), "json_invalid_reported");
    std::cout << "json_checks = 5" << std::endl;
}

void testServer(int port) {
    const tissdb::Client client(port);
    check(client.health().empty(), "health: " + client.health());
    const std::string database = "glia_client_test";
    check(client.dropDatabase(database).empty(), "drop database");
    check(client.createDatabase(database).empty(), "create database");
    check(client.createDatabase(database).empty(), "create database again");
    check(client.createCollection(database, "files").empty(), "create collection");
    std::vector<std::string> names;
    check(client.collections(database, names).empty() && names.size() == 1 && names[0] == "files", "collections listed");

    std::string big;
    for (int i = 0; i < 4000; ++i) big += "<line n=\"" + std::to_string(i) + "\">it's \xE4\xB8\xAD\\n</line>\n";
    const std::string document = "{\"path\": \"qtl.xml\", \"content\": " + json::quote(big) + "}";
    check(client.put(database, "files", "qtl.xml", document).empty(), "put");
    json::Value got;
    bool found = false;
    check(client.get(database, "files", "qtl.xml", got, found).empty() && found, "get");
    check(got.string("content") == big, "content kept exactly");
    check(got.string("_id") == "qtl.xml", "id kept");
    check(client.get(database, "files", "absent.xml", got, found).empty() && !found, "absent document");

    json::Value rows;
    check(client.query(database, "SELECT _id, path FROM files", rows).empty() && rows.items.size() == 1, "query rows");
    check(client.query(database, "SELEKT nonsense", rows) != "", "bad query reported");
    check(!client.put(database, "files", "../escape", "{}").empty(), "unsafe id refused");
    check(client.dropDatabase(database).empty(), "drop database at the end");
    std::cout << "tissdb_document_bytes = " << big.size() << std::endl;
    std::cout << "tissdb_server_checks = 14" << std::endl;

    const tissdb::Client nobody(1);
    check(!nobody.health().empty(), "closed port reported");
}
}

namespace fs = std::filesystem;

std::map<std::string, std::string> filesIn(const fs::path& directory) {
    std::map<std::string, std::string> files;
    for (const auto& entry : fs::recursive_directory_iterator(directory)) {
        if (!entry.is_regular_file()) continue;
        std::ifstream in(entry.path(), std::ios::binary);
        files[entry.path().lexically_relative(directory).generic_string()] =
            std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    return files;
}

size_t occurrences(const std::string& text, const std::string& what) {
    size_t count = 0;
    for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + what.size())) ++count;
    return count;
}

// Every table's records, to compare two imports.
std::map<std::string, std::vector<tissdb::Row>> allRecords(const tissdb::Client& client) {
    std::map<std::string, std::vector<tissdb::Row>> all;
    std::vector<std::string> names;
    client.collections(tissdb::kDatabase, names);
    for (const auto& name : names) tissdb::readTable(client, name, all[name]);
    return all;
}

// The data directory in TISSDB_DATA (a copy that can be written to), into records and back.
void testStore(int port, const fs::path& data) {
    const tissdb::Client client(port);
    {
        std::ofstream binary(data / "bytes.bin", std::ios::binary);
        binary << std::string("\x00\xff\xfe'; DROP\n-- x", 14);
        fs::create_directories(data / "deep" / "er");
        std::ofstream(data / "deep" / "er" / "it's; here.txt") << "-- not a comment;\n'quoted'\n";
    }
    const auto before = filesIn(data);
    tissdb::Counts counts;
    const std::string imported = tissdb::importDirectory(client, data, counts);
    check(imported.empty(), "import: " + imported);
    check(counts.files == static_cast<int>(before.size()), "every file imported");
    std::cout << "store_imported_files = " << counts.files << std::endl;
    std::cout << "store_imported_tables = " << counts.collections << std::endl;
    std::cout << "store_imported_records = " << counts.records << std::endl;

    // A record for each thing that the files hold.
    std::vector<tissdb::Row> rows;
    const auto rowsOf = [&](const char* table) {
        rows.clear();
        tissdb::readTable(client, table, rows);
        return rows.size();
    };
    const std::string qtl = before.at("qtl.xml");
    check(rowsOf("qtl_tasks") == occurrences(qtl, "<qtl:Task "), "a record for each task");
    check(rows.front().at("task_id") == "TASK-001" && !rows.front().at("title").empty(), "tasks in order, with their title");
    check(rowsOf("qtl_symptoms") == occurrences(qtl, "<qtl:Symptom "), "a record for each symptom");
    check(rowsOf("qtl_remediation_tasks") == occurrences(qtl, "<qtl:RemediationTask "), "a record for each remediation task");
    check(rowsOf("bypasses") == occurrences(before.at("bypass.xml"), "<bypass "), "a record for each bypass");
    check(rowsOf("rules_commands") == occurrences(before.at("rules.xml"), "<command "), "a record for each command");
    check(rowsOf("rules_params") == occurrences(before.at("rules.xml"), "<param "), "a record for each param");
    size_t translations = 0;
    for (const auto& [path, text] : before) {
        if (path.rfind("locales/", 0) == 0) translations += occurrences(text, "\n{\"") + (text.rfind("{\"", 0) == 0 ? 1 : 0);
    }
    check(rowsOf("catalog_entries") == translations, "a record for each translation");
    std::cout << "store_translation_records = " << translations << std::endl;
    check(rowsOf("yaml_settings") == 1 && rows.front().at("key") == "temp_base_dir", "a record for each setting");
    check(rowsOf("binary_files") == 1, "a record for the binary file");
    bool held = false;
    check(tissdb::holdsFile(client, "deep/er/it's; here.txt", held).empty() && held, "nested file held");
    check(tissdb::holdsFile(client, "absent.xml", held).empty() && !held, "absent file");

    // The files made from the records hold the same records again.
    const auto first = allRecords(client);
    const fs::path out = data.parent_path() / "exported";
    fs::remove_all(out);
    check(tissdb::exportDirectory(client, out, counts).empty(), "export");
    const auto exported = filesIn(out);
    check(exported.size() == before.size(), "every file exported");
    for (const char* exact : {"bytes.bin", "deep/er/it's; here.txt", "sample_cpp.log"}) check(exported.at(exact) == before.at(exact), exact);
    check(tissdb::importDirectory(client, out, counts).empty(), "import of the export");
    check(allRecords(client) == first, "the export holds the same records");

    const fs::path backup = data.parent_path() / "backup.sql";
    check(tissdb::writeSqlBackup(client, backup, counts).empty(), "backup written");
    std::cout << "store_backup_records = " << counts.records << std::endl;
    check(client.dropDatabase(tissdb::kDatabase).empty(), "database dropped");
    const std::string restored = tissdb::restoreSqlBackup(client, backup, counts);
    check(restored.empty(), "restore: " + restored);
    check(allRecords(client) == first, "the backup holds the same records");
    const fs::path again = data.parent_path() / "restored";
    fs::remove_all(again);
    check(tissdb::exportDirectory(client, again, counts).empty() && filesIn(again) == exported, "restored export equals the export");
    std::cout << "store_restored_files = " << counts.files << std::endl;
}

// Settings, and a server started and stopped. GLIA_HOME is a directory of the test's, and
// TISSDB_BIN the server.
void testService(const std::string& binary, int port) {
    tissdb::Settings settings;
    check(tissdb::loadSettings(settings).empty() && !settings.on && settings.port == tissdb::kDefaultPort, "default settings");
    settings.on = true;
    settings.installed = true;
    settings.port = port;
    settings.binary = binary;
    settings.repository = "/some where/repo";
    check(tissdb::saveSettings(settings).empty(), "settings saved");
    tissdb::Settings loaded;
    check(tissdb::loadSettings(loaded).empty() && loaded.on && loaded.port == port && loaded.binary == settings.binary &&
              loaded.repository == settings.repository, "settings read back");
    check(!tissdb::validPort(80) && !tissdb::validPort(70000) && tissdb::validPort(9876), "ports checked");

    bool started = false;
    const std::string problem = tissdb::startServer(settings, started);
    check(problem.empty() && started, "server started: " + problem);
    check(tissdb::Client(port).health().empty(), "started server answers");
    check(fs::exists(tissdb::pidFile()), "pid file written");
    check(tissdb::startServer(settings, started).empty() && !started, "running server kept");
    check(tissdb::stopServer(settings).empty(), "server stopped");
    check(!tissdb::Client(port).health().empty(), "stopped server is gone");
    check(!fs::exists(tissdb::pidFile()), "pid file removed");
    check(tissdb::stopServer(settings).empty(), "stopping nothing is fine");

    tissdb::Settings missing = settings;
    missing.binary = "/nowhere/tissdb";
    check(!tissdb::startServer(missing, started).empty() && !started, "missing server reported");
    std::cout << "service_checks = 13" << std::endl;
}

// glia's own files, one at a time: each comes back as glia writes it, from records of its kind.
void testAppFiles(int port) {
    const tissdb::Client client(port);
    check(client.dropDatabase(tissdb::kDatabase).empty() && client.createDatabase(tissdb::kDatabase).empty(), "empty database");
    const std::string taskbox =
        "# glia Taskbox. Fields are separated by tabs: task, id, done (0 or 1), start and end in minutes\n"
        "# since 1970-01-01 UTC (the end is the minute after the task), where it came from, and its text.\n"
        "unit\thours\ntask\t1\t0\t29000000\t29000060\tsdlc/design\tDraw it; it's \"quoted\" \xE4\xB8\xAD\ntask\t2\t1\t29000060\t29000120\t\tSecond\n";
    const std::string history = "status | 0 | 12 | 2026-12-29T21:00:00Z\nqtl | 5 | 340 | 2026-12-29T21:01:00Z\n";
    const std::string state = "{\n  \"last_cmd\": \"tissdb\",\n  \"tui_update_source\": \"/tmp/a b\"\n}\n";
    const std::string workflow =
        "# glia workflow template. \"stage NAME ALIAS\" starts a stage, and \"task STAGE TEXT\" adds a task\n"
        "# to it. {repo}, {commit}, {branch} and {path} are filled in for a repository.\n"
        "stage requirements req\ntask requirements Gather {repo} requirements\nstage design\n";
    const std::string plan = "# Plan\n\n- [ ] one\n- [x] two\n";
    const std::string config = "container_id: \"abc\"\ntheme: dark\n";
    const std::map<std::string, std::pair<std::string, std::string>> files = {
        {"~home/workflow/taskbox.tasks", {taskbox, "taskbox_entries"}},
        {"~home/command.history", {history, "command_runs"}},
        {"~repo/state.json", {state, "app_state"}},
        {"~home/workflow.conf", {workflow, "workflow_entries"}},
        {"~home/workflow/workflow.md", {plan, "text_lines"}},
        {"~home/configurations/mine.yaml", {config, "yaml_settings"}},
    };
    for (const auto& [key, expected] : files) {
        const std::string stored = tissdb::storeFile(client, key, expected.first);
        check(stored.empty(), "store " + key + ": " + stored);
        std::string content;
        bool exists = false;
        long long revision = 0;
        check(tissdb::loadFile(client, key, content, exists, revision).empty() && exists && revision == 1, "load " + key);
        check(content == expected.first, "the same content from records: " + key);
        std::vector<tissdb::Row> rows;
        tissdb::readTable(client, expected.second, rows);
        check(std::any_of(rows.begin(), rows.end(), [&](const tissdb::Row& row) { const bool mine = row.at("path") == key; return mine; }), "records in " + expected.second);
    }
    std::vector<tissdb::Row> tasks;
    tissdb::readTable(client, "taskbox_entries", tasks);
    check(tasks.size() == 3 && tasks[1].at("text") == "Draw it; it's \"quoted\" \xE4\xB8\xAD" && tasks[2].at("is_done") == "1", "a record for each task");

    // A second write replaces the file's records, and its revision goes up.
    const std::string shorter = "status | 0 | 9 | 2026-12-29T22:00:00Z\n";
    check(tissdb::storeFile(client, "~home/command.history", shorter).empty(), "store again");
    std::string content;
    bool exists = false;
    long long revision = 0;
    check(tissdb::loadFile(client, "~home/command.history", content, exists, revision).empty() && content == shorter && revision == 2, "rewritten");
    std::vector<tissdb::Row> runs;
    tissdb::readTable(client, "command_runs", runs);
    check(runs.size() == 1, "old records gone");
    // A file that isn't of its kind is kept as lines.
    check(tissdb::storeFile(client, "~home/command.history", "not a history line\n").empty(), "odd history stored");
    check(tissdb::loadFile(client, "~home/command.history", content, exists, revision).empty() && content == "not a history line\n", "odd history as lines");

    std::vector<std::string> keys;
    check(tissdb::listFiles(client, "~home/workflow/", keys).empty() && keys.size() == 2, "listed by prefix");
    check(tissdb::removeFile(client, "~home/workflow/workflow.md").empty(), "removed");
    check(tissdb::loadFile(client, "~home/workflow/workflow.md", content, exists, revision).empty() && !exists, "gone");
    check(tissdb::loadFile(client, "~home/absent", content, exists, revision).empty() && !exists, "absent file");

    // The data directory's export leaves glia's own files out.
    const fs::path out = fs::temp_directory_path() / "glia_app_export_test";
    fs::remove_all(out);
    tissdb::Counts counts;
    check(tissdb::exportDirectory(client, out, counts).empty() && counts.files == 0, "no own files in the data directory");
    fs::remove_all(out);
    std::cout << "app_file_checks = 25" << std::endl;
}

int main() {
    testJson();
    const char* port = std::getenv("TISSDB_PORT");
    if (!port) {
        std::cout << "tissdb_port_missing = 1  # set TISSDB_PORT to a running TissDB server's port" << std::endl;
        return 2;
    }
    testServer(std::atoi(port));
    if (const char* data = std::getenv("TISSDB_DATA")) testStore(std::atoi(port), data);
    const char* binary = std::getenv("TISSDB_BIN");
    const char* spare = std::getenv("TISSDB_SPARE_PORT");
    if (binary && spare) testService(binary, std::atoi(spare));
    testAppFiles(std::atoi(port));
    std::cout << "tissdb_checks_total = " << g_checks << std::endl;
    return 0;
}
