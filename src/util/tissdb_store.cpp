#include "tissdb_store.h"
#include "string_utils.h"
#include "unicode.h"
#include "xml_parser.h"
#include <algorithm>
#include <cstring>
#include <ctime>
#include <fstream>
#include <functional>
#include <iterator>
#include <regex>
#include <set>
#include <sstream>
#include <system_error>
#include <tuple>

namespace glia::util::tissdb {

namespace fs = std::filesystem;

const char* const kDatabase = "glia";

namespace {
constexpr std::uintmax_t kLargestFile = 64 * 1024 * 1024;
constexpr size_t kRowsPerInsert = 200;
const char* const kBase64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
const char* const kQtlNamespace = "urn:qtl:schema:v1";
const char* const kSchemaInstance = "http://www.w3.org/2001/XMLSchema-instance";

// ------------------------------------------------------------------ the tables ---
struct Table {
    std::string name;
    std::vector<std::string> columns;  // besides _id
    std::string order;                  // the column that orders its records
};

const std::vector<Table>& tables() {
    static const std::vector<Table> list = {
        {"glia_files", {"path", "format", "schema_location", "revision", "position"}, "position"},
        {"qtl_lists", {"path", "version", "description", "created_at"}, ""},
        {"qtl_tasks", {"task_id", "queue_index", "status", "created_at", "title", "error_description", "category", "priority", "position"}, "position"},
        {"qtl_symptoms", {"task_id", "symptom_id", "text", "position"}, "position"},
        {"qtl_remediation_tasks", {"task_id", "remediation_id", "text", "position"}, "position"},
        {"bypasses", {"rule", "file", "contains", "card", "reason", "position"}, "position"},
        {"rules_globals", {"name", "value", "position"}, "position"},
        {"rules_ui_strings", {"key", "value", "position"}, "position"},
        {"rules_commands", {"name", "description", "type", "target", "position"}, "position"},
        {"rules_params", {"command", "key", "value", "position"}, "position"},
        {"rules_list_items", {"command", "list", "item", "position"}, "position"},
        {"catalog_entries", {"path", "language", "source", "text", "position"}, "position"},
        {"yaml_settings", {"path", "key", "value", "quoting", "position"}, "position"},
        {"xml_nodes", {"path", "node_id", "parent_id", "name", "attributes", "text", "position"}, "position"},
        {"text_lines", {"path", "line_number", "text"}, "line_number"},
        {"binary_files", {"path", "bytes", "content_base64"}, ""},
        // glia's own files
        {"taskbox_entries", {"path", "kind", "task_id", "is_done", "start_minute", "end_minute", "source", "text", "position"}, "position"},
        {"command_runs", {"path", "command", "exit_code", "duration_ms", "ran_at", "position"}, "position"},
        {"app_state", {"path", "key", "value", "position"}, "position"},
        {"workflow_entries", {"path", "kind", "name", "value", "position"}, "position"},
    };
    return list;
}

const Table* tableNamed(const std::string& name) {
    for (const auto& table : tables()) {
        if (table.name == name) return &table;
    }
    return nullptr;
}

bool numeric(const std::string& column) {
    const bool number = column == "position" || column == "line_number" || column == "node_id" || column == "parent_id" || column == "bytes" ||
                        column == "revision";
    return number;
}

// The records of the directory, before they go to the database.
struct Records {
    std::map<std::string, std::vector<Row>> rows;
    long long position = 0;

    void add(const std::string& table, Row row) {
        const Table* known = tableNamed(table);
        if (known && std::find(known->columns.begin(), known->columns.end(), "position") != known->columns.end()) {
            row["position"] = std::to_string(++position);
        }
        rows[table].push_back(std::move(row));
    }
};

// ------------------------------------------------------------------- helpers ---
bool isUtf8(const std::string& text) {
    for (size_t at = 0; at < text.size();) {
        const auto point = codePointAt(text, at);
        if (!point.valid) return false;
        at += point.size;
    }
    return true;
}

std::string toBase64(const std::string& data) {
    std::string out;
    size_t i = 0;
    for (; i + 2 < data.size(); i += 3) {
        const unsigned value = (static_cast<unsigned char>(data[i]) << 16) | (static_cast<unsigned char>(data[i + 1]) << 8) |
                               static_cast<unsigned char>(data[i + 2]);
        out += kBase64[(value >> 18) & 63];
        out += kBase64[(value >> 12) & 63];
        out += kBase64[(value >> 6) & 63];
        out += kBase64[value & 63];
    }
    if (i < data.size()) {
        unsigned value = static_cast<unsigned char>(data[i]) << 16;
        if (i + 1 < data.size()) value |= static_cast<unsigned char>(data[i + 1]) << 8;
        out += kBase64[(value >> 18) & 63];
        out += kBase64[(value >> 12) & 63];
        out += i + 1 < data.size() ? kBase64[(value >> 6) & 63] : '=';
        out += '=';
    }
    return out;
}

bool fromBase64(const std::string& text, std::string& data) {
    data.clear();
    unsigned value = 0;
    int bits = 0;
    for (const char c : text) {
        if (c == '=') break;
        const char* found = c == '\0' ? nullptr : std::strchr(kBase64, c);
        if (!found) return false;
        value = (value << 6) | static_cast<unsigned>(found - kBase64);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            data += static_cast<char>((value >> bits) & 0xFF);
        }
    }
    return true;
}

std::string sqlText(const std::string& text) {
    std::string out = "'";
    for (const char c : text) {
        if (c == '\'') out += "''";
        else out += c;
    }
    return out + "'";
}

std::string sqlValue(const json::Value& value) {
    switch (value.type) {
        case json::Value::Type::Null: return "NULL";
        case json::Value::Type::Bool: return value.boolean ? "TRUE" : "FALSE";
        case json::Value::Type::Number: return value.text;
        case json::Value::Type::String: return sqlText(value.text);
        default: return sqlText("");
    }
}

// A path in the data directory that stays in it.
bool safeRelative(const std::string& relative) {
    if (relative.empty() || relative.find('\\') != std::string::npos || relative.find(':') != std::string::npos) return false;
    const fs::path path(fs::u8path(relative));
    if (path.is_absolute() || path.has_root_name() || path.has_root_directory()) return false;
    for (const auto& part : path) {
        if (part == ".." || part == "." || part.empty()) return false;
    }
    return true;
}

std::string readWhole(const fs::path& file, std::string& content) {
    std::error_code error;
    const auto size = fs::file_size(file, error);
    if (error) return "Unable to read " + file.string() + ": " + error.message();
    if (size > kLargestFile) return file.string() + " is too large for the database (" + std::to_string(size) + " bytes)";
    std::ifstream in(file, std::ios::binary);
    if (!in) return "Unable to read " + file.string();
    content.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return in.bad() ? "Unable to read " + file.string() : "";
}

// Writes beside the file and then replaces it, so that a failure leaves the file as it was.
std::string writeWhole(const fs::path& file, const std::string& content) {
    std::error_code error;
    fs::create_directories(file.parent_path(), error);
    if (error) return "Unable to make " + file.parent_path().string() + ": " + error.message();
    const fs::path temporary = file.string() + ".tissdb-export";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out << content;
        out.close();
        if (!out) {
            fs::remove(temporary, error);
            return "Unable to write " + file.string();
        }
    }
    fs::rename(temporary, file, error);
    if (error) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
        return "Unable to replace " + file.string() + ": " + error.message();
    }
    return "";
}

std::string xmlEscape(const std::string& text, bool attribute) {
    std::string out;
    for (const char c : text) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += attribute ? "&quot;" : "\""; break;
            default: out += c;
        }
    }
    return out;
}

std::string attributes(const std::vector<std::pair<std::string, std::string>>& pairs) {
    std::string out;
    for (const auto& [name, value] : pairs) {
        if (!value.empty()) out += " " + name + "=\"" + xmlEscape(value, true) + "\"";
    }
    return out;
}

std::string leaf(const std::string& indent, const std::string& name, const std::string& attrs, const std::string& text) {
    const auto result = indent + "<" + name + attrs + ">" + xmlEscape(text, false) + "</" + name + ">\n";
    return result;
}

std::string cell(const Row& row, const std::string& column) {
    const auto found = row.find(column);
    return found == row.end() ? std::string() : found->second;
}

using Node = glia::util::XmlNode;

bool onlyAttributes(const Node& node, const std::set<std::string>& allowed) {
    for (const auto& attribute : node.attributes) {
        if (!allowed.count(attribute.first)) return false;
    }
    return true;
}

bool isLeaf(const Node& node) {
    const bool leafNode = node.children.empty() && node.attributes.empty();
    return leafNode;
}

using Tables = std::map<std::string, std::vector<Row>>;

// --------------------------------------------------------------- the formats ---
// Each reads a file into records when it is of its kind, and makes it again from them.

bool fitsQtl(const Node& root) {
    if (root.name != "qtl:QueuedTaskList") return false;
    if (!onlyAttributes(root, {"xmlns:qtl", "xmlns:xsi", "xsi:schemaLocation", "version", "description", "createdAt"})) return false;
    for (const auto& task : root.children) {
        if (task->name != "qtl:Task" || !onlyAttributes(*task, {"id", "queueIndex", "status", "createdAt"})) return false;
        std::set<std::string> seen;
        for (const auto& part : task->children) {
            if (!seen.insert(part->name).second) return false;
            if (part->name == "qtl:Symptoms" || part->name == "qtl:RemediationTasks") {
                const std::string item = part->name == "qtl:Symptoms" ? "qtl:Symptom" : "qtl:RemediationTask";
                if (!part->attributes.empty()) return false;
                for (const auto& entry : part->children) {
                    if (entry->name != item || !entry->children.empty() || !onlyAttributes(*entry, {"id"})) return false;
                }
            } else if (part->name == "qtl:Title" || part->name == "qtl:ErrorDescription" || part->name == "qtl:Category" ||
                       part->name == "qtl:Priority") {
                if (!isLeaf(*part)) return false;
            } else {
                const auto result = false;
                return result;
            }
        }
    }
    return true;
}

void readQtl(const Node& root, const std::string& path, Records& records, Row& file) {
    file["schema_location"] = root.getAttribute("xsi:schemaLocation");
    records.add("qtl_lists", {{"path", path}, {"version", root.getAttribute("version")}, {"description", root.getAttribute("description")},
                              {"created_at", root.getAttribute("createdAt")}});
    for (const auto& task : root.children) {
        Row row = {{"task_id", task->getAttribute("id")}, {"queue_index", task->getAttribute("queueIndex")},
                   {"status", task->getAttribute("status")}, {"created_at", task->getAttribute("createdAt")}};
        for (const auto& part : task->children) {
            if (part->name == "qtl:Title") row["title"] = part->content;
            else if (part->name == "qtl:ErrorDescription") row["error_description"] = part->content;
            else if (part->name == "qtl:Category") row["category"] = part->content;
            else if (part->name == "qtl:Priority") row["priority"] = part->content;
        }
        records.add("qtl_tasks", row);
        for (const auto& part : task->children) {
            const bool symptoms = part->name == "qtl:Symptoms";
            if (!symptoms && part->name != "qtl:RemediationTasks") continue;
            for (const auto& entry : part->children) {
                records.add(symptoms ? "qtl_symptoms" : "qtl_remediation_tasks",
                            {{"task_id", row["task_id"]}, {symptoms ? "symptom_id" : "remediation_id", entry->getAttribute("id")}, {"text", entry->content}});
            }
        }
    }
}

std::string writeQtl(Tables& data, const Row& file) {
    Row list;
    for (const auto& row : data["qtl_lists"]) list = row;
    std::string out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<qtl:QueuedTaskList" +
                      attributes({{"xmlns:qtl", kQtlNamespace}, {"xmlns:xsi", kSchemaInstance}, {"xsi:schemaLocation", cell(file, "schema_location")},
                                  {"version", cell(list, "version")}, {"description", cell(list, "description")}, {"createdAt", cell(list, "created_at")}}) +
                      ">\n";
    for (const auto& task : data["qtl_tasks"]) {
        const std::string id = cell(task, "task_id");
        out += "  <qtl:Task" + attributes({{"id", id}, {"queueIndex", cell(task, "queue_index")}, {"status", cell(task, "status")},
                                          {"createdAt", cell(task, "created_at")}}) + ">\n";
        out += leaf("    ", "qtl:Title", "", cell(task, "title"));
        out += leaf("    ", "qtl:ErrorDescription", "", cell(task, "error_description"));
        out += leaf("    ", "qtl:Category", "", cell(task, "category"));
        out += leaf("    ", "qtl:Priority", "", cell(task, "priority"));
        for (const auto& [table, group, item, key] : {std::make_tuple("qtl_symptoms", "qtl:Symptoms", "qtl:Symptom", "symptom_id"),
                                                      std::make_tuple("qtl_remediation_tasks", "qtl:RemediationTasks", "qtl:RemediationTask", "remediation_id")}) {
            std::string entries;
            for (const auto& entry : data[table]) {
                if (cell(entry, "task_id") == id) entries += leaf("      ", item, attributes({{"id", cell(entry, key)}}), cell(entry, "text"));
            }
            if (!entries.empty()) out += std::string("    <") + group + ">\n" + entries + "    </" + group + ">\n";
        }
        out += "  </qtl:Task>\n";
    }
    return out + "</qtl:QueuedTaskList>\n";
}

bool fitsBypass(const Node& root) {
    if (root.name != "bypasses" || !root.attributes.empty()) return false;
    for (const auto& entry : root.children) {
        if (entry->name != "bypass" || !onlyAttributes(*entry, {"rule", "file", "contains", "card"})) return false;
        if (entry->children.size() > 1) return false;
        for (const auto& reason : entry->children) {
            if (reason->name != "reason" || !isLeaf(*reason)) return false;
        }
    }
    return true;
}

void readBypass(const Node& root, Records& records) {
    for (const auto& entry : root.children) {
        Row row = {{"rule", entry->getAttribute("rule")}, {"file", entry->getAttribute("file")},
                   {"contains", entry->getAttribute("contains")}, {"card", entry->getAttribute("card")}, {"reason", ""}};
        for (const auto& reason : entry->children) row["reason"] = reason->content;
        records.add("bypasses", row);
    }
}

std::string writeBypass(Tables& data) {
    std::string out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<bypasses>\n";
    for (const auto& row : data["bypasses"]) {
        out += "  <bypass" + attributes({{"rule", cell(row, "rule")}, {"file", cell(row, "file")}, {"contains", cell(row, "contains")},
                                        {"card", cell(row, "card")}}) + ">\n";
        out += leaf("    ", "reason", "", cell(row, "reason"));
        out += "  </bypass>\n";
    }
    return out + "</bypasses>\n";
}

bool fitsRules(const Node& root) {
    if (root.name != "glia_rules" || !onlyAttributes(root, {"xmlns:xsi", "xsi:noNamespaceSchemaLocation"})) return false;
    int globals = 0;
    for (const auto& child : root.children) {
        if (child->name == "globals") {
            if (++globals > 1 || !child->attributes.empty()) return false;
            std::set<std::string> seen;
            for (const auto& part : child->children) {
                if (!seen.insert(part->name).second) return false;
                if (part->name == "extensions" || part->name == "ignored_dirs") {
                    if (!isLeaf(*part)) return false;
                } else if (part->name == "ui_strings") {
                    for (const auto& text : part->children) {
                        if (text->name != "string" || !text->children.empty() || !onlyAttributes(*text, {"key", "value"})) return false;
                    }
                } else {
                    const auto result = false;
                    return result;
                }
            }
        } else if (child->name == "command") {
            if (!onlyAttributes(*child, {"name", "description", "type", "target"})) return false;
            std::set<std::string> lists;
            for (const auto& part : child->children) {
                if (part->name == "param") {
                    if (!part->children.empty() || !onlyAttributes(*part, {"key", "value"})) return false;
                } else if (part->name == "list") {
                    if (part->children.empty() || !onlyAttributes(*part, {"name"}) || !lists.insert(part->getAttribute("name")).second) return false;
                    for (const auto& item : part->children) {
                        if (item->name != "item" || !isLeaf(*item)) return false;
                    }
                } else {
                    const auto result = false;
                    return result;
                }
            }
        } else {
            const auto result = false;
            return result;
        }
    }
    return true;
}

void readRules(const Node& root, Records& records, Row& file) {
    file["schema_location"] = root.getAttribute("xsi:noNamespaceSchemaLocation");
    for (const auto& child : root.children) {
        if (child->name == "globals") {
            for (const auto& part : child->children) {
                if (part->name == "ui_strings") {
                    for (const auto& text : part->children) {
                        records.add("rules_ui_strings", {{"key", text->getAttribute("key")}, {"value", text->getAttribute("value")}});
                    }
                } else {
                    records.add("rules_globals", {{"name", part->name}, {"value", part->content}});
                }
            }
            continue;
        }
        const std::string name = child->getAttribute("name");
        records.add("rules_commands", {{"name", name}, {"description", child->getAttribute("description")},
                                       {"type", child->getAttribute("type")}, {"target", child->getAttribute("target")}});
        for (const auto& part : child->children) {
            if (part->name == "param") {
                records.add("rules_params", {{"command", name}, {"key", part->getAttribute("key")}, {"value", part->getAttribute("value")}});
                continue;
            }
            for (const auto& item : part->children) {
                records.add("rules_list_items", {{"command", name}, {"list", part->getAttribute("name")}, {"item", item->content}});
            }
        }
    }
}

std::string writeRules(Tables& data, const Row& file) {
    std::string out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<glia_rules" +
                      attributes({{"xmlns:xsi", kSchemaInstance}, {"xsi:noNamespaceSchemaLocation", cell(file, "schema_location")}}) + ">\n";
    const auto& globals = data["rules_globals"];
    const auto& strings = data["rules_ui_strings"];
    if (!globals.empty() || !strings.empty()) {
        out += "  <globals>\n";
        for (const auto& row : globals) out += leaf("    ", cell(row, "name"), "", cell(row, "value"));
        if (!strings.empty()) {
            out += "    <ui_strings>\n";
            for (const auto& row : strings) out += "      <string" + attributes({{"key", cell(row, "key")}, {"value", cell(row, "value")}}) + "/>\n";
            out += "    </ui_strings>\n";
        }
        out += "  </globals>\n";
    }
    for (const auto& command : data["rules_commands"]) {
        const std::string name = cell(command, "name");
        // Its params and lists in the order that they came, a list where its first item was.
        std::vector<std::pair<long long, std::string>> parts;
        for (const auto& row : data["rules_params"]) {
            if (cell(row, "command") != name) continue;
            parts.emplace_back(std::atoll(cell(row, "position").c_str()),
                               "    <param" + attributes({{"key", cell(row, "key")}, {"value", cell(row, "value")}}) + "/>\n");
        }
        std::map<std::string, std::pair<long long, std::string>> lists;
        for (const auto& row : data["rules_list_items"]) {
            if (cell(row, "command") != name) continue;
            auto& list = lists[cell(row, "list")];
            if (list.second.empty()) list.first = std::atoll(cell(row, "position").c_str());
            list.second += leaf("        ", "item", "", cell(row, "item"));
        }
        for (const auto& [list, part] : lists) {
            parts.emplace_back(part.first, "    <list" + attributes({{"name", list}}) + ">\n" + part.second + "    </list>\n");
        }
        std::sort(parts.begin(), parts.end(), [](const auto& a, const auto& b) {
            const bool before = a.first < b.first;
            return before;
        });
        const std::string head = "  <command" + attributes({{"name", name}, {"description", cell(command, "description")},
                                                            {"type", cell(command, "type")}, {"target", cell(command, "target")}});
        if (parts.empty()) {
            out += head + "/>\n";
            continue;
        }
        out += head + ">\n";
        for (const auto& part : parts) out += part.second;
        out += "  </command>\n";
    }
    return out + "</glia_rules>\n";
}

// {"English", "translation"}, one a line, as data/locales/CODE.inc has them.
std::string unescapeC(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '\\' || i + 1 == text.size()) {
            out += text[i];
            continue;
        }
        const char c = text[++i];
        out += c == 'n' ? '\n' : c == 't' ? '\t' : c;
    }
    return out;
}

std::string escapeC(const std::string& text) {
    std::string out;
    for (const char c : text) {
        if (c == '\n') out += "\\n";
        else if (c == '\t') out += "\\t";
        else if (c == '\\' || c == '"') out += std::string("\\") + c;
        else out += c;
    }
    return out;
}

bool readCatalog(const std::string& relative, const std::string& text, Records& records) {
    if (relative.rfind("locales/", 0) != 0 || fs::u8path(relative).extension() != ".inc") return false;
    static const std::regex entry(R"re(^\{"((?:[^"\\]|\\.)*)", "((?:[^"\\]|\\.)*)"\},?\r?$)re");
    std::vector<Row> rows;
    std::istringstream lines(text);
    const std::string language = fs::u8path(relative).stem().u8string();
    for (std::string line; std::getline(lines, line);) {
        const std::string plain = trim(line);
        if (plain.empty() || plain.rfind("//", 0) == 0) continue;
        std::smatch found;
        if (!std::regex_match(line, found, entry)) return false;
        rows.push_back({{"path", relative}, {"language", language}, {"source", unescapeC(found[1])}, {"text", unescapeC(found[2])}});
    }
    if (rows.empty()) return false;
    for (auto& row : rows) records.add("catalog_entries", row);
    return true;
}

std::string writeCatalog(const std::vector<Row>& rows) {
    std::string out;
    for (const auto& row : rows) out += "{\"" + escapeC(cell(row, "source")) + "\", \"" + escapeC(cell(row, "text")) + "\"},\n";
    return out;
}

// key: value lines, with comments and blank lines between them.
bool readYaml(const std::string& relative, const std::string& text, Records& records) {
    const std::string extension = fs::u8path(relative).extension().string();
    if (extension != ".yaml" && extension != ".yml") return false;
    static const std::regex setting(R"re(^([A-Za-z0-9_.\-]+):[ \t]*(.*?)[ \t]*\r?$)re");
    std::vector<Row> rows;
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);) {
        const std::string plain = trim(line);
        if (plain.empty() || plain[0] == '#') continue;
        std::smatch found;
        if (!std::regex_match(line, found, setting)) return false;
        std::string value = found[2];
        std::string quoting = "plain";
        if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
            quoting = "double";
            value = unescapeC(value.substr(1, value.size() - 2));
        } else if (value.size() >= 2 && value.front() == '\'' && value.back() == '\'') {
            quoting = "single";
            value = value.substr(1, value.size() - 2);
        } else if (value.empty() || std::strchr("{[&*!|>%@`#'\"", value.front()) || value.find(" #") != std::string::npos) {
            return false;  // nested, or more than a value
        }
        rows.push_back({{"path", relative}, {"key", found[1]}, {"value", value}, {"quoting", quoting}});
    }
    if (rows.empty()) return false;
    for (auto& row : rows) records.add("yaml_settings", row);
    return true;
}

std::string writeYaml(const std::vector<Row>& rows) {
    std::string out;
    for (const auto& row : rows) {
        const std::string value = cell(row, "value");
        const std::string quoting = cell(row, "quoting");
        out += cell(row, "key") + ": ";
        if (quoting == "double") out += "\"" + escapeC(value) + "\"";
        else if (quoting == "single") out += "'" + value + "'";
        else out += value;
        out += "\n";
    }
    return out;
}

void readXmlNodes(const Node& node, const std::string& path, long long parent, long long& next, Records& records) {
    const long long id = ++next;
    std::string attrs = "{";
    for (const auto& [name, value] : node.attributes) attrs += (attrs.size() > 1 ? ", " : "") + json::quote(name) + ": " + json::quote(value);
    attrs += "}";
    records.add("xml_nodes", {{"path", path}, {"node_id", std::to_string(id)}, {"parent_id", std::to_string(parent)}, {"name", node.name},
                              {"attributes", attrs}, {"text", node.children.empty() ? node.content : ""}});
    for (const auto& child : node.children) readXmlNodes(*child, path, id, next, records);
}

std::string writeXmlNodes(const std::vector<Row>& rows) {
    std::map<std::string, std::vector<const Row*>> children;
    const Row* root = nullptr;
    for (const auto& row : rows) {
        if (cell(row, "parent_id") == "0") root = &row;
        else children[cell(row, "parent_id")].push_back(&row);
    }
    std::string out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    if (!root) return out;
    std::function<void(const Row&, const std::string&)> write = [&](const Row& row, const std::string& indent) {
        json::Value attrs;
        std::string head = indent + "<" + cell(row, "name");
        if (json::parse(cell(row, "attributes"), attrs).empty()) {
            for (const auto& member : attrs.members) head += " " + member.first + "=\"" + xmlEscape(member.second.text, true) + "\"";
        }
        const auto kids = children.find(cell(row, "node_id"));
        if (kids == children.end()) {
            const std::string text = cell(row, "text");
            out += text.empty() ? head + "/>\n" : head + ">" + xmlEscape(text, false) + "</" + cell(row, "name") + ">\n";
            return;
        }
        out += head + ">\n";
        for (const Row* child : kids->second) write(*child, indent + "  ");
        out += indent + "</" + cell(row, "name") + ">\n";
    };
    write(*root, "");
    return out;
}

void readLines(const std::string& relative, const std::string& text, Records& records) {
    std::istringstream lines(text);
    int number = 0;
    for (std::string line; std::getline(lines, line);) {
        records.add("text_lines", {{"path", relative}, {"line_number", std::to_string(++number)}, {"text", line}});
    }
}

std::string writeLines(const std::vector<Row>& rows) {
    std::string out;
    for (const auto& row : rows) out += cell(row, "text") + "\n";
    return out;
}

// ------------------------------------------------------------ glia's own files ---
std::string baseName(const std::string& key) {
    const size_t slash = key.rfind('/');
    return slash == std::string::npos ? key : key.substr(slash + 1);
}

std::vector<std::string> linesOf(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
    }
    return lines;
}

std::vector<std::string> fieldsOf(const std::string& line, const std::string& separator) {
    std::vector<std::string> fields;
    size_t start = 0;
    for (size_t at; (at = line.find(separator, start)) != std::string::npos; start = at + separator.size()) fields.push_back(line.substr(start, at - start));
    fields.push_back(line.substr(start));
    return fields;
}

// The Taskbox's tasks (workflow/taskbox.tasks): "unit\tNAME" and "task\tid\tdone\tstart\tend\tsource\ttext".
bool readTaskbox(const std::string& key, const std::string& text, Records& records) {
    std::vector<Row> rows;
    for (const auto& line : linesOf(text)) {
        if (line.empty() || line[0] == '#') continue;
        const auto fields = fieldsOf(line, "\t");
        const bool unit = fields.size() == 2 && fields[0] == "unit";
        const bool task = fields.size() == 7 && fields[0] == "task";
        if (!unit && !task) return false;
        if (unit) rows.push_back({{"path", key}, {"kind", "unit"}, {"text", fields[1]}});
        else rows.push_back({{"path", key}, {"kind", "task"}, {"task_id", fields[1]}, {"is_done", fields[2]}, {"start_minute", fields[3]},
                             {"end_minute", fields[4]}, {"source", fields[5]}, {"text", fields[6]}});
    }
    for (auto& row : rows) records.add("taskbox_entries", row);
    return true;
}

std::string writeTaskbox(const std::vector<Row>& rows) {
    std::string out = "# glia Taskbox. Fields are separated by tabs: task, id, done (0 or 1), start and end in minutes\n"
                      "# since 1970-01-01 UTC (the end is the minute after the task), where it came from, and its text.\n";
    for (const auto& row : rows) {
        if (cell(row, "kind") == "unit") out += "unit\t" + cell(row, "text") + "\n";
        else out += "task\t" + cell(row, "task_id") + "\t" + cell(row, "is_done") + "\t" + cell(row, "start_minute") + "\t" +
                    cell(row, "end_minute") + "\t" + cell(row, "source") + "\t" + cell(row, "text") + "\n";
    }
    return out;
}

// command.history: "command | exit code | milliseconds | time".
bool readHistory(const std::string& key, const std::string& text, Records& records) {
    std::vector<Row> rows;
    for (const auto& line : linesOf(text)) {
        if (line.empty()) continue;
        const auto fields = fieldsOf(line, " | ");
        if (fields.size() != 4) return false;
        rows.push_back({{"path", key}, {"command", fields[0]}, {"exit_code", fields[1]}, {"duration_ms", fields[2]}, {"ran_at", fields[3]}});
    }
    for (auto& row : rows) records.add("command_runs", row);
    return true;
}

std::string writeHistory(const std::vector<Row>& rows) {
    std::string out;
    for (const auto& row : rows) {
        out += cell(row, "command") + " | " + cell(row, "exit_code") + " | " + cell(row, "duration_ms") + " | " + cell(row, "ran_at") + "\n";
    }
    return out;
}

// state.json: an object of texts, one key a record.
bool readState(const std::string& key, const std::string& text, Records& records) {
    json::Value object;
    if (!json::parse(text, object).empty() || object.type != json::Value::Type::Object) return false;
    for (const auto& member : object.members) {
        if (member.second.type != json::Value::Type::String) return false;
    }
    for (const auto& member : object.members) records.add("app_state", {{"path", key}, {"key", member.first}, {"value", member.second.text}});
    return true;
}

std::string writeState(const std::vector<Row>& rows) {
    std::string out = "{\n";
    for (size_t i = 0; i < rows.size(); ++i) {
        out += "  " + json::quote(cell(rows[i], "key")) + ": " + json::quote(cell(rows[i], "value")) + (i + 1 < rows.size() ? "," : "") + "\n";
    }
    return out + "}\n";
}

// workflow.conf and templates/NAME.conf: "stage NAME [ALIAS]" and "task STAGE TEXT".
bool readWorkflow(const std::string& key, const std::string& text, Records& records) {
    std::vector<Row> rows;
    for (const auto& line : linesOf(text)) {
        const std::string plain = trim(line);
        if (plain.empty() || plain[0] == '#') continue;
        const size_t space = plain.find(' ');
        const std::string kind = plain.substr(0, space);
        const std::string rest = space == std::string::npos ? "" : trim(plain.substr(space + 1));
        const size_t next = rest.find(' ');
        const std::string name = rest.substr(0, next);
        const std::string value = next == std::string::npos ? "" : trim(rest.substr(next + 1));
        if ((kind != "stage" && kind != "task") || name.empty() || (kind == "task" && value.empty())) return false;
        rows.push_back({{"path", key}, {"kind", kind}, {"name", name}, {"value", value}});
    }
    for (auto& row : rows) records.add("workflow_entries", row);
    return true;
}

std::string writeWorkflow(const std::vector<Row>& rows) {
    std::string out = "# glia workflow template. \"stage NAME ALIAS\" starts a stage, and \"task STAGE TEXT\" adds a task\n"
                      "# to it. {repo}, {commit}, {branch} and {path} are filled in for a repository.\n";
    for (const auto& row : rows) {
        const std::string value = cell(row, "value");
        out += cell(row, "kind") + " " + cell(row, "name") + (value.empty() ? "" : " " + value) + "\n";
    }
    return out;
}

// Reads a file into the records of the first kind that it is.
void readFileInto(const std::string& relative, const std::string& content, Records& records) {
    Row file = {{"path", relative}, {"schema_location", ""}};
    const std::string extension = fs::u8path(relative).extension().string();
    const auto root = (extension == ".xml" || extension == ".xsd") && isUtf8(content) ? XmlParser::parseText(content) : nullptr;
    const std::string name = baseName(relative);
    const bool own = relative.rfind("~", 0) == 0;
    if (own && isUtf8(content) && name == "taskbox.tasks" && readTaskbox(relative, content, records)) {
        file["format"] = "taskbox";
    } else if (own && isUtf8(content) && name == "command.history" && readHistory(relative, content, records)) {
        file["format"] = "history";
    } else if (own && isUtf8(content) && name == "state.json" && readState(relative, content, records)) {
        file["format"] = "state";
    } else if (own && isUtf8(content) && extension == ".conf" && readWorkflow(relative, content, records)) {
        file["format"] = "workflow";
    } else if (!isUtf8(content)) {
        file["format"] = "binary";
        records.add("binary_files", {{"path", relative}, {"bytes", std::to_string(content.size())}, {"content_base64", toBase64(content)}});
    } else if (root && !own && relative == "qtl.xml" && fitsQtl(*root)) {
        file["format"] = "qtl";
        readQtl(*root, relative, records, file);
    } else if (root && !own && relative == "bypass.xml" && fitsBypass(*root)) {
        file["format"] = "bypass";
        readBypass(*root, records);
    } else if (root && !own && relative == "rules.xml" && fitsRules(*root)) {
        file["format"] = "rules";
        readRules(*root, records, file);
    } else if (root) {
        file["format"] = "xml";
        long long next = 0;
        readXmlNodes(*root, relative, 0, next, records);
    } else if (readCatalog(relative, content, records)) {
        file["format"] = "catalog";
    } else if (readYaml(relative, content, records)) {
        file["format"] = "yaml";
    } else {
        file["format"] = "lines";
        readLines(relative, content, records);
    }
    records.add("glia_files", file);
}

std::string resetDatabase(const Client& client) {
    std::string problem = client.dropDatabase(kDatabase);
    if (problem.empty()) problem = client.createDatabase(kDatabase);
    return problem;
}

std::string createTable(const Client& client, const Table& table) {
    std::string statement = "CREATE TABLE " + table.name + " (_id TEXT";
    for (const auto& column : table.columns) statement += ", " + column + (numeric(column) ? " INTEGER" : " TEXT");
    json::Value result;
    return client.query(kDatabase, statement + ")", result);
}

// The records of a table, a few hundred to each INSERT. The values go as parameters, which
// TissDB keeps as they are.
std::string insertRows(const Client& client, const Table& table, const std::vector<Row>& rows, const std::string& idPrefix = "") {
    std::string columns = "_id";
    std::string marks = "?";
    for (const auto& column : table.columns) {
        columns += ", " + column;
        marks += ", ?";
    }
    for (size_t start = 0; start < rows.size(); start += kRowsPerInsert) {
        std::string values;
        std::string params = "[";
        for (size_t i = start; i < rows.size() && i < start + kRowsPerInsert; ++i) {
            values += (values.empty() ? "(" : ", (") + marks + ")";
            params += (i == start ? "" : ", ") + json::quote(table.name + "-" + idPrefix + std::to_string(i + 1));
            for (const auto& column : table.columns) {
                const std::string value = cell(rows[i], column);
                const bool number = numeric(column) && !value.empty() && value.find_first_not_of("0123456789") == std::string::npos;
                params += ", " + (number ? value : json::quote(value));
            }
        }
        json::Value result;
        const std::string problem = client.query(kDatabase, "INSERT INTO " + table.name + " (" + columns + ") VALUES " + values, params + "]", result);
        if (!problem.empty()) return problem;
    }
    return "";
}

// An INSERT of the backup with its quoted texts as ? marks, and the texts as parameters.
void parameterize(const std::string& statement, std::string& marked, std::string& params) {
    marked.clear();
    params = "[";
    bool first = true;
    for (size_t i = 0; i < statement.size(); ++i) {
        if (statement[i] != '\'') {
            marked += statement[i];
            continue;
        }
        std::string text;
        for (++i; i < statement.size(); ++i) {
            if (statement[i] != '\'') {
                text += statement[i];
            } else if (i + 1 < statement.size() && statement[i + 1] == '\'') {
                text += '\'';
                ++i;
            } else {
                break;
            }
        }
        marked += "?";
        params += (first ? "" : ", ") + json::quote(text);
        first = false;
    }
    params += "]";
}

Row rowOf(const json::Value& object) {
    Row row;
    for (const auto& [name, value] : object.members) {
        if (name == "_id") continue;
        if (value.type == json::Value::Type::String || value.type == json::Value::Type::Number) row[name] = value.text;
        else if (value.type == json::Value::Type::Bool) row[name] = value.boolean ? "true" : "false";
    }
    return row;
}

// Statements of a script, each ended by ; outside a quoted text. Lines that start with -- outside
// one are comments.
std::vector<std::string> statementsOf(const std::string& script) {
    std::vector<std::string> statements;
    std::string current;
    bool quoted = false;
    bool blankLine = true;  // nothing but spaces yet on this line
    for (size_t i = 0; i < script.size(); ++i) {
        const char c = script[i];
        if (!quoted && blankLine && script.compare(i, 2, "--") == 0) {
            const size_t end = script.find('\n', i);
            i = end == std::string::npos ? script.size() : end;
            continue;
        }
        if (c == '\'') quoted = !quoted;  // '' inside a text turns it off and on again
        if (c == ';' && !quoted) {
            if (!trim(current).empty()) statements.push_back(trim(current));
            current.clear();
            continue;
        }
        current += c;
        if (c == '\n') blankLine = !quoted;
        else if (c != ' ' && c != '\t' && c != '\r') blankLine = false;
    }
    if (!trim(current).empty()) statements.push_back(trim(current));
    return statements;
}
}

std::string utcNow() {
    const std::time_t now = std::time(nullptr);
    char text[32] = "";
    if (const std::tm* utc = std::gmtime(&now)) std::strftime(text, sizeof text, "%Y-%m-%dT%H:%M:%SZ", utc);
    return text;
}

std::string readTable(const Client& client, const std::string& table, std::vector<Row>& rows) {
    rows.clear();
    std::vector<std::string> names;
    std::string problem = client.collections(kDatabase, names);
    if (!problem.empty()) return problem;
    if (std::find(names.begin(), names.end(), table) == names.end()) return "";
    json::Value result;
    problem = client.query(kDatabase, "SELECT * FROM " + table, result);
    if (!problem.empty()) return problem;
    for (const auto& item : result.items) rows.push_back(rowOf(item));
    const Table* known = tableNamed(table);
    const std::string order = known ? known->order : "";
    if (!order.empty()) {
        std::stable_sort(rows.begin(), rows.end(), [&](const Row& a, const Row& b) {
            const bool before = std::atoll(cell(a, order).c_str()) < std::atoll(cell(b, order).c_str());
            return before;
        });
    }
    return "";
}

std::string holdsFile(const Client& client, const std::string& relative, bool& held) {
    held = false;
    std::vector<Row> files;
    const std::string problem = readTable(client, "glia_files", files);
    for (const auto& row : files) held = held || cell(row, "path") == relative;
    return problem;
}

std::string importDirectory(const Client& client, const fs::path& directory, Counts& counts) {
    counts = Counts();
    std::error_code error;
    if (!fs::is_directory(directory, error)) return "There is no data directory at " + directory.string();
    std::vector<std::string> paths;
    for (fs::recursive_directory_iterator it(directory, fs::directory_options::none, error), end; !error && it != end; it.increment(error)) {
        if (it->is_symlink() || !it->is_regular_file()) continue;
        const std::string relative = it->path().lexically_relative(directory).generic_u8string();
        if (!safeRelative(relative)) return "A file's name can't be kept in the database: " + relative;
        paths.push_back(relative);
    }
    if (error) return "Unable to read " + directory.string() + ": " + error.message();
    std::sort(paths.begin(), paths.end());

    Records records;
    for (const auto& relative : paths) {
        std::string content;
        const std::string problem = readWhole(directory / fs::u8path(relative), content);
        if (!problem.empty()) return problem;
        readFileInto(relative, content, records);
        ++counts.files;
        counts.bytes += content.size();
    }

    std::string problem = resetDatabase(client);
    if (!problem.empty()) return problem;
    for (const auto& table : tables()) {
        const auto found = records.rows.find(table.name);
        if (found == records.rows.end()) continue;
        problem = createTable(client, table);
        if (problem.empty()) problem = insertRows(client, table, found->second);
        if (!problem.empty()) return problem;
        ++counts.collections;
        counts.records += static_cast<int>(found->second.size());
    }
    return "";
}

std::string exportDirectory(const Client& client, const fs::path& directory, Counts& counts) {
    counts = Counts();
    Tables data;
    for (const auto& table : tables()) {
        const std::string problem = readTable(client, table.name, data[table.name]);
        if (!problem.empty()) return problem;
        if (!data[table.name].empty()) ++counts.collections;
        counts.records += static_cast<int>(data[table.name].size());
    }
    const auto ofPath = [&](const std::string& table, const std::string& path) {
        std::vector<Row> rows;
        for (const auto& row : data[table]) {
            if (cell(row, "path") == path) rows.push_back(row);
        }
        return rows;
    };
    // Every file is made and checked before any is written.
    std::map<std::string, std::string> files;
    for (const auto& file : data["glia_files"]) {
        const std::string relative = cell(file, "path");
        if (relative.rfind("~", 0) == 0) continue;  // glia's own files, which aren't in the data directory
        if (!safeRelative(relative)) return "The database has a file that would be outside the data directory: " + relative;
        const std::string format = cell(file, "format");
        if (format == "qtl") files[relative] = writeQtl(data, file);
        else if (format == "bypass") files[relative] = writeBypass(data);
        else if (format == "rules") files[relative] = writeRules(data, file);
        else if (format == "catalog") files[relative] = writeCatalog(ofPath("catalog_entries", relative));
        else if (format == "yaml") files[relative] = writeYaml(ofPath("yaml_settings", relative));
        else if (format == "xml") files[relative] = writeXmlNodes(ofPath("xml_nodes", relative));
        else if (format == "lines") files[relative] = writeLines(ofPath("text_lines", relative));
        else if (format == "binary") {
            const auto rows = ofPath("binary_files", relative);
            if (rows.size() != 1 || !fromBase64(cell(rows.front(), "content_base64"), files[relative])) return "Invalid content for " + relative;
        } else {
            const auto result = "The database has " + relative + " in a format glia doesn't know: " + format;
            return result;
        }
    }
    for (const auto& [relative, content] : files) {
        const std::string problem = writeWhole(directory / fs::u8path(relative), content);
        if (!problem.empty()) return problem;
        ++counts.files;
        counts.bytes += content.size();
    }
    return "";
}

std::string writeSqlBackup(const Client& client, const fs::path& file, Counts& counts) {
    counts = Counts();
    std::vector<std::string> names;
    std::string problem = client.collections(kDatabase, names);
    if (!problem.empty()) return problem;
    std::sort(names.begin(), names.end());
    std::ostringstream script;
    script << "-- Glia data in TissDB: a backup of the database " << kDatabase << ".\n";
    script << "-- Created: " << utcNow() << "\n";
    script << "-- Each statement ends with a semicolon, and is sent to TissDB on its own as POST /" << kDatabase << "/_query.\n";
    script << "-- Restore it with: glia tissdb on --restore. It sends the quoted texts of each INSERT as parameters,\n";
    script << "-- as TissDB reads a quoted text that looks like a time, such as '2026-05-27' or '50', as one.\n\n";
    for (const auto& collection : names) {
        json::Value rows;
        problem = client.query(kDatabase, "SELECT * FROM " + collection, rows);
        if (!problem.empty()) return problem;
        std::vector<std::string> columns = {"_id"};
        if (const Table* known = tableNamed(collection)) {
            columns.insert(columns.end(), known->columns.begin(), known->columns.end());
        } else {
            std::set<std::string> seen;
            for (const auto& row : rows.items) {
                for (const auto& member : row.members) seen.insert(member.first);
            }
            seen.erase("_id");
            columns.insert(columns.end(), seen.begin(), seen.end());
        }
        script << "CREATE TABLE " << collection << " (";
        for (size_t i = 0; i < columns.size(); ++i) script << (i ? ", " : "") << columns[i] << (numeric(columns[i]) ? " INTEGER" : " TEXT");
        script << ");\n";
        std::string list;
        for (size_t i = 0; i < columns.size(); ++i) list += (i ? ", " : "") + columns[i];
        for (size_t start = 0; start < rows.items.size(); start += kRowsPerInsert) {
            script << "INSERT INTO " << collection << " (" << list << ") VALUES\n";
            for (size_t i = start; i < rows.items.size() && i < start + kRowsPerInsert; ++i) {
                script << (i == start ? "  (" : ",\n  (");
                for (size_t c = 0; c < columns.size(); ++c) {
                    const json::Value* value = rows.items[i].find(columns[c]);
                    script << (c ? ", " : "") << (value ? sqlValue(*value) : "''");
                }
                script << ")";
            }
            script << ";\n";
        }
        script << "\n";
        ++counts.collections;
        counts.records += static_cast<int>(rows.items.size());
        if (collection == "glia_files") counts.files = static_cast<int>(rows.items.size());
    }
    const std::string text = script.str();
    counts.bytes = text.size();
    return writeWhole(file, text);
}

std::string restoreSqlBackup(const Client& client, const fs::path& file, Counts& counts) {
    counts = Counts();
    std::string script;
    std::string problem = readWhole(file, script);
    if (!problem.empty()) return problem;
    const auto statements = statementsOf(script);
    // A backup of an empty database has only its heading.
    if (statements.empty() && script.rfind("-- Glia data in TissDB", 0) != 0) return file.string() + " isn't a backup of glia's data";
    for (const auto& statement : statements) {
        const std::string start = toLower(statement.substr(0, 12));
        if (start.rfind("create table", 0) != 0 && start.rfind("insert into", 0) != 0) {
            const auto result = "The backup has a statement that isn't CREATE TABLE or INSERT: " + statement.substr(0, 60);
            return result;
        }
    }
    problem = resetDatabase(client);
    if (!problem.empty()) return problem;
    for (const auto& statement : statements) {
        json::Value result;
        if (toLower(statement.substr(0, 6)) == "insert") {
            std::string marked, params;
            parameterize(statement, marked, params);
            problem = client.query(kDatabase, marked, params, result);
        } else {
            problem = client.query(kDatabase, statement, result);
        }
        if (!problem.empty()) return problem + " (in " + file.string() + ")";
    }
    problem = countFiles(client, counts);
    counts.bytes = script.size();
    return problem;
}

std::string countFiles(const Client& client, Counts& counts) {
    counts = Counts();
    std::vector<std::string> names;
    std::string problem = client.collections(kDatabase, names);
    if (!problem.empty()) return problem;
    for (const auto& table : names) {
        json::Value rows;
        problem = client.query(kDatabase, "SELECT COUNT(*) FROM " + table, rows);
        if (!problem.empty()) return problem;
        int count = 0;
        for (const auto& row : rows.items) {
            for (const auto& member : row.members) {
                if (member.first != "_id" && member.second.type == json::Value::Type::Number) count = std::atoi(member.second.text.c_str());
            }
        }
        ++counts.collections;
        counts.records += count;
        if (table == "glia_files") counts.files = count;
    }
    return "";
}

// ------------------------------------------------------- one file at a time ---
namespace {
// The table that holds the records of a file of a format that has a path column.
std::string tableOfFormat(const std::string& format) {
    static const std::map<std::string, std::string> tablesByFormat = {
        {"taskbox", "taskbox_entries"}, {"history", "command_runs"}, {"state", "app_state"}, {"workflow", "workflow_entries"},
        {"yaml", "yaml_settings"}, {"lines", "text_lines"}, {"xml", "xml_nodes"}, {"binary", "binary_files"}, {"catalog", "catalog_entries"}};
    const auto found = tablesByFormat.find(format);
    return found == tablesByFormat.end() ? std::string() : found->second;
}

// A short, steady name for a file, so that its records' ids are its own.
std::string fileTag(const std::string& key) {
    unsigned long long hash = 1469598103934665603ULL;
    for (const unsigned char c : key) hash = (hash ^ c) * 1099511628211ULL;
    static const char* const kDigits = "0123456789abcdef";
    std::string tag;
    for (int shift = 60; shift >= 0; shift -= 4) tag += kDigits[(hash >> shift) & 15];
    return tag + "-";
}

std::string rowsWhere(const Client& client, const std::string& table, const std::string& key, std::vector<Row>& rows) {
    rows.clear();
    json::Value result;
    const std::string problem = client.query(kDatabase, "SELECT * FROM " + table + " WHERE path = ?", "[" + json::quote(key) + "]", result);
    if (!problem.empty()) return problem;
    for (const auto& item : result.items) rows.push_back(rowOf(item));
    const Table* known = tableNamed(table);
    if (known && !known->order.empty()) {
        std::stable_sort(rows.begin(), rows.end(), [&](const Row& a, const Row& b) {
            const bool before = std::atoll(cell(a, known->order).c_str()) < std::atoll(cell(b, known->order).c_str());
            return before;
        });
    }
    return "";
}

std::string deleteWhere(const Client& client, const std::string& table, const std::string& key) {
    json::Value result;
    return client.query(kDatabase, "DELETE FROM " + table + " WHERE path = ?", "[" + json::quote(key) + "]", result);
}

std::string tablesThere(const Client& client, std::set<std::string>& names) {
    std::vector<std::string> list;
    const std::string problem = client.collections(kDatabase, list);
    names.insert(list.begin(), list.end());
    return problem;
}

// The file's row of glia_files, and whether there is one.
std::string fileRow(const Client& client, const std::string& key, Row& row, bool& found) {
    found = false;
    std::set<std::string> names;
    std::string problem = tablesThere(client, names);
    if (!problem.empty() || !names.count("glia_files")) return problem;
    std::vector<Row> rows;
    problem = rowsWhere(client, "glia_files", key, rows);
    if (problem.empty() && !rows.empty()) {
        row = rows.front();
        found = true;
    }
    return problem;
}
}

std::string storeFile(const Client& client, const std::string& key, const std::string& content) {
    if (key.rfind("~", 0) != 0) return "Not a key of glia's own files: " + key;
    Row old;
    bool existed = false;
    std::string problem = fileRow(client, key, old, existed);
    if (!problem.empty()) return problem;
    Records records;
    readFileInto(key, content, records);
    records.rows["glia_files"].front()["revision"] = std::to_string(std::atoll(cell(old, "revision").c_str()) + 1);

    std::set<std::string> names;
    problem = tablesThere(client, names);
    if (!problem.empty()) return problem;
    // The file's records go, and the ones made from its content take their place.
    if (existed) {
        const std::string table = tableOfFormat(cell(old, "format"));
        if (!table.empty() && names.count(table)) problem = deleteWhere(client, table, key);
        if (problem.empty()) problem = deleteWhere(client, "glia_files", key);
        if (!problem.empty()) return problem;
    }
    for (const auto& [name, rows] : records.rows) {
        const Table* table = tableNamed(name);
        if (!table) continue;
        if (!names.count(name)) {
            problem = createTable(client, *table);
            if (!problem.empty()) return problem;
            names.insert(name);
        }
        problem = insertRows(client, *table, rows, fileTag(key));
        if (!problem.empty()) return problem;
    }
    return "";
}

std::string loadFile(const Client& client, const std::string& key, std::string& content, bool& exists, long long& revision) {
    content.clear();
    revision = 0;
    Row file;
    std::string problem = fileRow(client, key, file, exists);
    if (!problem.empty() || !exists) return problem;
    revision = std::atoll(cell(file, "revision").c_str());
    const std::string format = cell(file, "format");
    const std::string table = tableOfFormat(format);
    if (table.empty()) return key + " is kept in a format that glia doesn't know for its own files: " + format;
    std::vector<Row> rows;
    std::set<std::string> names;
    problem = tablesThere(client, names);
    if (problem.empty() && names.count(table)) problem = rowsWhere(client, table, key, rows);
    if (!problem.empty()) return problem;
    if (format == "taskbox") content = writeTaskbox(rows);
    else if (format == "history") content = writeHistory(rows);
    else if (format == "state") content = writeState(rows);
    else if (format == "workflow") content = writeWorkflow(rows);
    else if (format == "yaml") content = writeYaml(rows);
    else if (format == "lines") content = writeLines(rows);
    else if (format == "xml") content = writeXmlNodes(rows);
    else if (format == "catalog") content = writeCatalog(rows);
    else if (rows.size() != 1 || !fromBase64(cell(rows.front(), "content_base64"), content)) return "Invalid content for " + key;
    return "";
}

std::string fileRevision(const Client& client, const std::string& key, long long& revision, bool& exists) {
    Row file;
    const std::string problem = fileRow(client, key, file, exists);
    revision = exists ? std::atoll(cell(file, "revision").c_str()) : 0;
    return problem;
}

std::string removeFile(const Client& client, const std::string& key) {
    Row file;
    bool exists = false;
    std::string problem = fileRow(client, key, file, exists);
    if (!problem.empty() || !exists) return problem;
    std::set<std::string> names;
    problem = tablesThere(client, names);
    const std::string table = tableOfFormat(cell(file, "format"));
    if (problem.empty() && !table.empty() && names.count(table)) problem = deleteWhere(client, table, key);
    if (problem.empty()) problem = deleteWhere(client, "glia_files", key);
    return problem;
}

std::string listFiles(const Client& client, const std::string& prefix, std::vector<std::string>& keys) {
    keys.clear();
    std::vector<Row> files;
    const std::string problem = readTable(client, "glia_files", files);
    for (const auto& row : files) {
        const std::string key = cell(row, "path");
        if (key.rfind(prefix, 0) == 0) keys.push_back(key);
    }
    std::sort(keys.begin(), keys.end());
    return problem;
}

}
