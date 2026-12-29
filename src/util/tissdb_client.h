#ifndef GLIA_UTIL_TISSDB_CLIENT_H
#define GLIA_UTIL_TISSDB_CLIENT_H

#include "json_value.h"
#include <string>
#include <vector>

// A TissDB server's REST API (quanta_tissu/tissdb): databases, their collections, documents by
// id, and TissQL queries. Each call returns what went wrong, or "".
namespace glia::util::tissdb {

// The token that a TissDB server accepts as an administrator's. It is built into the server.
extern const char* const kAdminToken;

class Client {
public:
    explicit Client(int port, std::string host = "127.0.0.1", std::string token = kAdminToken);

    int port() const;
    // "" if a TissDB server answers /_health.
    std::string health() const;
    std::string databases(std::vector<std::string>& names) const;
    std::string createDatabase(const std::string& database) const;
    std::string dropDatabase(const std::string& database) const;
    std::string collections(const std::string& database, std::vector<std::string>& names) const;
    std::string createCollection(const std::string& database, const std::string& collection) const;
    std::string dropCollection(const std::string& database, const std::string& collection) const;
    // The document is a JSON object. Its id is kept as _id.
    std::string put(const std::string& database, const std::string& collection, const std::string& id,
                    const std::string& document) const;
    // found is false, and nothing is wrong, if there is no such document.
    std::string get(const std::string& database, const std::string& collection, const std::string& id,
                    json::Value& document, bool& found) const;
    // One statement. rows is the JSON array of the result.
    std::string query(const std::string& database, const std::string& statement, json::Value& rows) const;
    // With a JSON array of values for its ? marks. TissDB keeps them as they are, where it reads
    // a quoted text in the statement that looks like a time, such as '2026-05-27' or '50', as one.
    std::string query(const std::string& database, const std::string& statement, const std::string& params, json::Value& rows) const;

private:
    std::string call(const std::string& method, const std::string& path, const std::string& body, int& status,
                     std::string& answer, int timeoutMs = 30000) const;
    std::string m_host;
    int m_port;
    std::string m_token;
};

// Whether a name can be used in a URL as a database, collection or document id.
bool safeName(const std::string& name);

}

#endif
