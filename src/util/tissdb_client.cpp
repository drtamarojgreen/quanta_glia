#include "tissdb_client.h"
#include "http_client.h"
#include "string_utils.h"
#include <algorithm>

namespace glia::util::tissdb {

const char* const kAdminToken = "static_test_token";

namespace {
constexpr int kHealthTimeoutMs = 2000;

std::string firstLine(const std::string& text) {
    const std::string trimmed = trim(text);
    const size_t end = trimmed.find('\n');
    const std::string line = end == std::string::npos ? trimmed : trimmed.substr(0, end);
    return line.size() > 300 ? line.substr(0, 300) + "..." : line;
}

std::string namesFrom(const std::string& answer, std::vector<std::string>& names) {
    json::Value list;
    const std::string problem = json::parse(answer, list);
    if (!problem.empty()) return "TissDB's list isn't JSON: " + problem;
    if (list.type != json::Value::Type::Array) return "TissDB's list isn't a JSON array";
    names.clear();
    for (const auto& item : list.items) {
        if (item.type == json::Value::Type::String) names.push_back(item.text);
    }
    return "";
}
}

bool safeName(const std::string& name) {
    if (name.empty() || name.size() > 128 || name[0] == '_' || name[0] == '.') return false;
    for (const char c : name) {
        const bool allowed = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
        if (!allowed) return false;
    }
    return true;
}

Client::Client(int port, std::string host, std::string token) : m_host(std::move(host)), m_port(port), m_token(std::move(token)) {}

int Client::port() const {
    const auto result = m_port;
    return result;
}

std::string Client::call(const std::string& method, const std::string& path, const std::string& body, int& status,
                         std::string& answer, int timeoutMs) const {
    http::Request request;
    request.host = m_host;
    request.port = m_port;
    request.method = method;
    request.path = path;
    request.body = body;
    request.timeoutMs = timeoutMs;
    request.headers = {{"Authorization", "Bearer " + m_token}, {"Content-Type", "application/json"}};
    const http::Response response = http::send(request);
    status = response.status;
    answer = response.body;
    if (!response.problem.empty()) return "TissDB on port " + std::to_string(m_port) + " didn't answer: " + response.problem;
    return "";
}

std::string Client::health() const {
    int status = 0;
    std::string answer;
    const std::string problem = call("GET", "/_health", "", status, answer, kHealthTimeoutMs);
    if (!problem.empty()) return problem;
    if (status != 200) return "Port " + std::to_string(m_port) + " answers, but not as TissDB: HTTP " + std::to_string(status);
    return "";
}

std::string Client::databases(std::vector<std::string>& names) const {
    int status = 0;
    std::string answer;
    std::string problem = call("GET", "/_databases", "", status, answer);
    if (problem.empty() && status != 200) problem = "TissDB couldn't list its databases: " + firstLine(answer);
    if (problem.empty()) problem = namesFrom(answer, names);
    return problem;
}

std::string Client::createDatabase(const std::string& database) const {
    if (!safeName(database)) return "Not a database name TissDB can take: " + database;
    std::vector<std::string> names;
    std::string problem = databases(names);
    if (!problem.empty()) return problem;
    for (const auto& name : names) {
        if (name == database) return "";
    }
    int status = 0;
    std::string answer;
    problem = call("PUT", "/" + database, "", status, answer);
    if (problem.empty() && status != 200 && status != 201) problem = "TissDB didn't create the database " + database + ": " + firstLine(answer);
    return problem;
}

std::string Client::dropDatabase(const std::string& database) const {
    if (!safeName(database)) return "Not a database name TissDB can take: " + database;
    // TissDB answers 500 for a database that isn't there, so that is looked at first.
    std::vector<std::string> names;
    std::string problem = databases(names);
    if (!problem.empty()) return problem;
    if (std::find(names.begin(), names.end(), database) == names.end()) return "";
    int status = 0;
    std::string answer;
    problem = call("DELETE", "/" + database, "", status, answer);
    if (problem.empty() && status >= 300) problem = "TissDB didn't remove the database " + database + ": " + firstLine(answer);
    return problem;
}

std::string Client::collections(const std::string& database, std::vector<std::string>& names) const {
    int status = 0;
    std::string answer;
    std::string problem = call("GET", "/" + database + "/_collections", "", status, answer);
    if (problem.empty() && status != 200) problem = "TissDB couldn't list the collections of " + database + ": " + firstLine(answer);
    if (problem.empty()) problem = namesFrom(answer, names);
    return problem;
}

std::string Client::createCollection(const std::string& database, const std::string& collection) const {
    if (!safeName(collection)) return "Not a collection name TissDB can take: " + collection;
    int status = 0;
    std::string answer;
    std::string problem = call("PUT", "/" + database + "/" + collection, "", status, answer);
    if (problem.empty() && status != 200 && status != 201) problem = "TissDB didn't create the collection " + collection + ": " + firstLine(answer);
    return problem;
}

std::string Client::dropCollection(const std::string& database, const std::string& collection) const {
    int status = 0;
    std::string answer;
    std::string problem = call("DELETE", "/" + database + "/" + collection, "", status, answer);
    if (problem.empty() && status >= 300 && status != 404) problem = "TissDB didn't remove the collection " + collection + ": " + firstLine(answer);
    return problem;
}

std::string Client::put(const std::string& database, const std::string& collection, const std::string& id,
                        const std::string& document) const {
    if (!safeName(id)) return "Not a document id TissDB can take: " + id;
    int status = 0;
    std::string answer;
    std::string problem = call("PUT", "/" + database + "/" + collection + "/" + id, document, status, answer);
    if (problem.empty() && status != 200 && status != 201) problem = "TissDB didn't store " + collection + "/" + id + ": " + firstLine(answer);
    return problem;
}

std::string Client::get(const std::string& database, const std::string& collection, const std::string& id,
                        json::Value& document, bool& found) const {
    found = false;
    if (!safeName(id)) return "Not a document id TissDB can take: " + id;
    int status = 0;
    std::string answer;
    std::string problem = call("GET", "/" + database + "/" + collection + "/" + id, "", status, answer);
    if (!problem.empty() || status == 404) return problem;
    if (status != 200) return "TissDB didn't give " + collection + "/" + id + ": " + firstLine(answer);
    problem = json::parse(answer, document);
    if (!problem.empty()) return "TissDB's " + collection + "/" + id + " isn't JSON: " + problem;
    found = document.type == json::Value::Type::Object;
    return found ? "" : "TissDB's " + collection + "/" + id + " isn't a JSON object";
}

std::string Client::query(const std::string& database, const std::string& statement, json::Value& rows) const {
    const auto result = query(database, statement, "", rows);
    return result;
}

std::string Client::query(const std::string& database, const std::string& statement, const std::string& params, json::Value& rows) const {
    int status = 0;
    std::string answer;
    const std::string body = "{\"query\": " + json::quote(statement) + (params.empty() ? "" : ", \"params\": " + params) + "}";
    std::string problem = call("POST", "/" + database + "/_query", body, status, answer);
    if (!problem.empty()) return problem;
    if (status != 200) return "TissDB refused the query: " + firstLine(answer);
    problem = json::parse(answer, rows);
    if (!problem.empty()) return "TissDB's result isn't JSON: " + problem;
    return rows.type == json::Value::Type::Array ? "" : "TissDB's result isn't a JSON array";
}

}
