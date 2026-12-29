#include "audit.h"
#include "../util/app_files.h"
#include <chrono>
#include <iomanip>
#include <sstream>
#include <fstream>

namespace glia::audit {

void Audit::log(const std::string& action, const std::string& target, const std::string& rationale) {
    auto now = std::chrono::system_clock::now();
    auto in_time_t = std::chrono::system_clock::to_time_t(now);
    std::ostringstream out;
    out << std::put_time(std::gmtime(&in_time_t), "%Y-%m-%dT%H:%M:%S") << "Z | "
        << action << " | " << target << " | " << rationale << "\n";
    // To TissDB while its plugin keeps the repository's audit ledger.
    glia::util::appfiles::append("audit.ledger", out.str());
}

std::vector<AuditEntry> Audit::search(const std::string& query) {
    std::vector<AuditEntry> results;
    std::string content;
    bool exists = false;
    glia::util::appfiles::read("audit.ledger", content, exists);
    std::istringstream in(content);
    std::string line;
    while (std::getline(in, line)) {
        if (line.find(query) != std::string::npos) {
            std::stringstream ss(line);
            std::string t, a, tr, r;
            std::getline(ss, t, '|');
            std::getline(ss, a, '|');
            std::getline(ss, tr, '|');
            std::getline(ss, r, '|');
            results.push_back({t, a, tr, r});
        }
    }
    return results;
}

} // namespace glia::audit
