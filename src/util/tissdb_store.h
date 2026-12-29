#ifndef GLIA_UTIL_TISSDB_STORE_H
#define GLIA_UTIL_TISSDB_STORE_H

#include "tissdb_client.h"
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

// A repository's data directory, kept in TissDB as records: each file is read for what it
// holds, and each thing it holds is a row of a table of its kind.
//
//   glia_files             path, format, schema_location, position: each file, and its kind
//   qtl_lists              path, version, description, created_at: data/qtl.xml's list
//   qtl_tasks              task_id, queue_index, status, created_at, title, error_description,
//                          category, priority, position
//   qtl_symptoms           task_id, symptom_id, text, position
//   qtl_remediation_tasks  task_id, remediation_id, text, position
//   bypasses               rule, file, contains, card, reason, position: data/bypass.xml
//   rules_globals          name, value, position: data/rules.xml's extensions and ignored_dirs
//   rules_ui_strings       key, value, position
//   rules_commands         name, description, type, target, position
//   rules_params           command, key, value, position
//   rules_list_items       command, list, item, position
//   catalog_entries        path, language, source, text, position: data/locales/*.inc
//   yaml_settings          path, key, value, quoting, position: YAML files of key: value lines
//   xml_nodes              path, node_id, parent_id, name, attributes, text, position: other XML
//   text_lines             path, line_number, text: other text, such as logs
//   binary_files           path, bytes, content_base64: what isn't text
//
// The files are made again from the rows, so what the rows don't hold, such as comments and
// spacing, isn't kept. Each function returns what went wrong, or "".
namespace glia::util::tissdb {

extern const char* const kDatabase;  // glia

struct Counts {
    int files = 0;
    int collections = 0;
    int records = 0;
    std::uintmax_t bytes = 0;
};

using Row = std::map<std::string, std::string>;

// Every file in the directory, as records in a database emptied for them.
std::string importDirectory(const Client& client, const std::filesystem::path& directory, Counts& counts);

// Every file of the database, made from its records, into the directory. Files that the
// database doesn't have are left.
std::string exportDirectory(const Client& client, const std::filesystem::path& directory, Counts& counts);

// A SQL script of TissQL statements that makes the database again: a CREATE TABLE for each
// table, and INSERTs of its records.
std::string writeSqlBackup(const Client& client, const std::filesystem::path& file, Counts& counts);

// Empties the database, and runs the statements of such a script.
std::string restoreSqlBackup(const Client& client, const std::filesystem::path& file, Counts& counts);

// The records of a table, in their order. A table that isn't there has none.
std::string readTable(const Client& client, const std::string& table, std::vector<Row>& rows);

// Whether the database holds a file of the data directory, by its path there.
std::string holdsFile(const Client& client, const std::string& relative, bool& held);

// How many files, tables and records the database holds.
std::string countFiles(const Client& client, Counts& counts);

// glia's own files, one at a time, by a key that says whose they are: ~home/ and the path in
// $GLIA_HOME, such as ~home/workflow/taskbox.tasks, or ~repo/ and the path in the repository,
// such as ~repo/state.json. Their records are in tables of their kind too:
//
//   taskbox_entries   path, kind, task_id, is_done, start_minute, end_minute, source, text, position
//   command_runs      path, command, exit_code, duration_ms, ran_at, position
//   app_state         path, key, value, position
//   workflow_entries  path, kind, name, value, position
//
// and yaml_settings or text_lines for the rest. Each write adds 1 to the file's revision in glia_files.
std::string storeFile(const Client& client, const std::string& key, const std::string& content);
// exists is false, and nothing is wrong, when the database hasn't the file.
std::string loadFile(const Client& client, const std::string& key, std::string& content, bool& exists, long long& revision);
std::string removeFile(const Client& client, const std::string& key);
// Only the revision, without reading the records.
std::string fileRevision(const Client& client, const std::string& key, long long& revision, bool& exists);
// The keys that start with the prefix, sorted.
std::string listFiles(const Client& client, const std::string& prefix, std::vector<std::string>& keys);

// The time in UTC, as 2026-12-29T21:00:00Z.
std::string utcNow();

}

#endif
