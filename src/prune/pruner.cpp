#include "pruner.h"
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;

namespace glia::prune {

namespace {
bool isWord(char c) {
    const auto byte = static_cast<unsigned char>(c);
    return byte >= 0x80 || std::isalnum(byte) != 0 || c == '_';
}

// The whole name, as scripts/pruner.py matches it: api isn't in fastapi, api-client or api.extra,
// and is in org/api.git.
bool namesExactly(const std::string& text, const std::string& name) {
    for (size_t at = text.find(name); at != std::string::npos; at = text.find(name, at + 1)) {
        if (at > 0 && (isWord(text[at - 1]) || text[at - 1] == '-' || text[at - 1] == '.')) continue;
        const size_t end = at + name.size();
        if (end == text.size()) return true;
        if (isWord(text[end]) || text[end] == '-') continue;
        if (text[end] == '.' && end + 1 < text.size() && isWord(text[end + 1])) {
            const bool gitSuffix = text.compare(end, 4, ".git") == 0 && (end + 4 == text.size() || !isWord(text[end + 4]));
            if (!gitSuffix) continue;
        }
        return true;
    }
    return false;
}
}

std::set<std::string> Pruner::buildDependencyMap(const std::string& kbPath) {
    std::set<std::string> deps;
    std::vector<std::string> manifests = {"requirements.txt", "package.json", "go.mod", "pom.xml"};

    std::vector<std::string> repoNames;
    if (fs::exists(kbPath)) {
        for (auto const& dir_entry : fs::directory_iterator(kbPath)) {
            if (dir_entry.is_directory()) repoNames.push_back(dir_entry.path().filename().string());
        }

        for (auto const& dir_entry : fs::recursive_directory_iterator(kbPath)) {
            if (!dir_entry.is_regular_file()) continue;
            std::string filename = dir_entry.path().filename().string();
            bool isManifest = false;
            for (const auto& m : manifests) if (filename == m) { isManifest = true; break; }

            if (isManifest) {
                std::ifstream f(dir_entry.path());
                if (!f.is_open()) throw std::runtime_error("Unable to read " + dir_entry.path().string() + ", so nothing was pruned");
                {
                    // Its own name doesn't make a repository a dependency.
                    const std::string owner = dir_entry.path().lexically_relative(kbPath).begin()->string();
                    std::string content((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
                    for (const auto& name : repoNames) {
                        if (name != owner && namesExactly(content, name)) deps.insert(name);
                    }
                }
            }
        }
    }
    return deps;
}

std::chrono::system_clock::time_point Pruner::lastChange(const std::string& repoPath) {
    bool found = false;
    fs::file_time_type newest{};
    for (fs::recursive_directory_iterator it(repoPath), end; it != end; ++it) {
        if (it->path().filename() == ".git") {  // which git rewrites when it only looks
            it.disable_recursion_pending();
            continue;
        }
        if (it->is_symlink() || !it->is_regular_file()) continue;
        const auto changed = fs::last_write_time(it->path());
        if (!found || changed > newest) newest = changed;
        found = true;
    }
    if (!found) newest = fs::last_write_time(repoPath);
    // file_time_type has its own clock and epoch, so convert via the time since now.
    const auto sinceNow = newest - fs::file_time_type::clock::now();
    const auto when = std::chrono::system_clock::now() + std::chrono::duration_cast<std::chrono::system_clock::duration>(sinceNow);
    return when;
}

int Pruner::ageInDays(const RepoPruneRecord& repo) {
    const auto since = std::chrono::system_clock::now() - repo.lastActivity;
    const auto days = std::chrono::duration_cast<std::chrono::hours>(since).count() / 24;
    return static_cast<int>(days);
}

float Pruner::calculateScore(const RepoPruneRecord& repo, const std::map<std::string, float>& weights, int ageThresholdDays) {
    const int age = ageInDays(repo);
    float normalizedAge = std::min((float)age / (float)ageThresholdDays, 1.0f);

    float uw = weights.count("usage") ? weights.at("usage") : 0.5f;
    float aw = weights.count("age") ? weights.at("age") : 0.2f;
    float rw = weights.count("redundancy") ? weights.at("redundancy") : 0.2f;
    float ew = weights.count("ethics") ? weights.at("ethics") : 0.1f;

    return (1.0f - repo.usageScore) * uw + normalizedAge * aw + repo.redundancyScore * rw + repo.ethicsRiskScore * ew;
}

std::string Pruner::makeDecision(float score, const std::map<std::string, float>& thresholds) {
    float dt = thresholds.count("delete") ? thresholds.at("delete") : 0.9f;
    float at = thresholds.count("archive") ? thresholds.at("archive") : 0.7f;
    float rt = thresholds.count("review") ? thresholds.at("review") : 0.5f;

    if (score >= dt) return "DELETE";
    if (score >= at) return "ARCHIVE";
    if (score >= rt) return "REVIEW";
    return "KEEP";
}

bool Pruner::execute(const std::string& repoPath, const std::string& decision, const std::string& archivePath, bool dryRun) {
    if (decision == "KEEP" || decision == "REVIEW") return true;
    fs::path p(repoPath);
    if (decision == "ARCHIVE") {
        fs::path dest = fs::path(archivePath) / p.filename();
        // rename would take the place of an empty directory, and stop at one that isn't.
        std::error_code error;
        if (fs::exists(fs::symlink_status(dest, error))) throw std::runtime_error(dest.string() + " exists already");
        if (dryRun) { std::cout << "[DRY RUN] Archiving " << p.filename() << " to " << dest << std::endl; return true; }
        fs::create_directories(archivePath);
        fs::rename(p, dest);
        return true;
    }
    if (decision == "DELETE") {
        if (dryRun) { std::cout << "[DRY RUN] Deleting " << p.filename() << std::endl; return true; }
        fs::remove_all(p);
        return true;
    }
    return false;
}

} // namespace glia::prune
