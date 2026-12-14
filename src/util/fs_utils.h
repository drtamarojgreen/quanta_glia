#ifndef GLIA_UTIL_FS_UTILS_H
#define GLIA_UTIL_FS_UTILS_H
#include <cstdlib>
#include <filesystem>
#include <random>
#include <string>
#include <system_error>
#include <vector>

namespace glia::util {
    namespace fs = std::filesystem;

    inline std::string findRepoRoot() {
        fs::path curr = fs::current_path();
        while (curr.has_parent_path()) {
            if (fs::exists(curr / "data" / "rules.xml") || fs::exists(curr / ".git")) {
                return curr.string();
            }
            if (curr.parent_path() == curr) break;  // reached the filesystem root
            curr = curr.parent_path();
        }
        return fs::current_path().string();
    }

    // A directory in the temporary directory that only this user can read, or "".
    inline fs::path createPrivateDirectory(const std::string& prefix) {
        std::error_code error;
        std::random_device random;
        const fs::path directory = fs::temp_directory_path(error) / (prefix + std::to_string(random()) + std::to_string(random()));
        if (error || !fs::create_directory(directory, error)) return fs::path();
        fs::permissions(directory, fs::perms::owner_all, error);
        return directory;
    }

    inline std::string expandUser(const std::string& path) {
        if (path.empty() || path[0] != '~') return path;
        if (path.size() > 1 && path[1] != '/' && path[1] != '\\') return path;
        const char* h = std::getenv("HOME");
#ifdef _WIN32
        if (!h) h = std::getenv("USERPROFILE");
#endif
        if (!h) return path;
        return std::string(h) + path.substr(1);
    }

    // $GLIA_HOME, or ~/.glia.
    inline std::string gliaHome() {
        if (const char* override_ = std::getenv("GLIA_HOME")) {
            if (*override_) return expandUser(override_);
        }
        const char* h = std::getenv("HOME");
#ifdef _WIN32
        if (!h) h = std::getenv("USERPROFILE");
#endif
        std::string base = h ? h : fs::temp_directory_path().string();
        return (fs::path(base) / ".glia").string();
    }

    // The build installs data/rules.xml here. Only this copy is read, so a checkout
    // that glia is run inside can't define commands for it.
    inline std::string findRulesXml() {
        return (fs::path(gliaHome()) / "rules.xml").string();
    }
}
#endif
