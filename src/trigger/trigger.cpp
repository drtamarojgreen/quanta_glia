#include "trigger.h"
#include "../util/app_files.h"
#include "../util/fs_utils.h"
#include "../util/string_utils.h"
#include <chrono>
#include <filesystem>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace glia::trigger {

namespace {
// In <GLIA_HOME>, rather than the directory glia runs in, which can be a repository that the
// command commits.
std::string historyPath() {
    const std::string path = (std::filesystem::path(glia::util::gliaHome()) / "command.history").string();
    return path;
}

std::string utcIsoNow() {
    const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    const std::tm* gm = std::gmtime(&now);
    std::ostringstream ss;
    if (gm) ss << std::put_time(gm, "%Y-%m-%dT%H:%M:%SZ");
    return ss.str();
}

bool parseHistoryInt(const std::string& raw, long long& out) {
    bool ok = false;
    try {
        size_t pos = 0;
        const long long val = std::stoll(raw, &pos);
        if (pos == raw.size()) {
            out = val;
            ok = true;
        }
    } catch (const std::exception&) {
        ok = false;
    }
    return ok;
}
}

void TriggerEngine::record(const HistoryEntry& entry) {
    std::error_code ec;
    std::filesystem::create_directories(glia::util::gliaHome(), ec);
    const std::string ts = entry.timestamp.empty() ? utcIsoNow() : entry.timestamp;
    std::ostringstream line;
    line << entry.command << " | " << entry.exitCode << " | " << entry.durationMs << " | " << ts << "\n";
    // To TissDB while its plugin keeps glia's own files.
    glia::util::appfiles::append(historyPath(), line.str());
}

std::vector<HistoryEntry> TriggerEngine::load() {
    std::vector<HistoryEntry> entries;
    std::string content;
    bool exists = false;
    glia::util::appfiles::read(historyPath(), content, exists);
    std::istringstream in(content);
    std::string line;
    while (std::getline(in, line)) {
        const std::string clean = glia::util::trim(line);
        if (clean.empty()) continue;
        std::vector<std::string> parts;
        std::stringstream ss(clean);
        std::string part;
        while (std::getline(ss, part, '|')) parts.push_back(glia::util::trim(part));
        if (parts.size() < 3) continue;
        long long code = 0;
        long long dur = 0;
        if (!parseHistoryInt(parts[1], code) || !parseHistoryInt(parts[2], dur)) continue;
        std::string ts = parts.size() >= 4 ? parts[3] : "";
        entries.push_back({parts[0], static_cast<int>(code), dur, ts});
    }
    return entries;
}

long long TriggerEngine::averageDurationMs(const std::string& command) {
    long long total = 0;
    long long count = 0;
    for (const auto& entry : load()) {
        if (entry.command != command) continue;
        total += entry.durationMs;
        ++count;
    }
    if (count == 0) return -1;
    return total / count;
}

std::vector<std::string> TriggerEngine::analyze() {
    std::vector<std::string> suggestions;
    int failures = 0;
    for (const auto& entry : load()) {
        if (entry.exitCode != 0) failures++;
    }
    if (failures > 3) suggestions.push_back("High failure rate detected. Check your configuration.");
    return suggestions;
}
}
