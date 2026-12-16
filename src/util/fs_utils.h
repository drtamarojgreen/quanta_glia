#ifndef GLIA_UTIL_FS_UTILS_H
#define GLIA_UTIL_FS_UTILS_H
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <random>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
extern "C" __declspec(dllimport) unsigned long __stdcall GetFileAttributesW(const wchar_t*);
#endif

namespace glia::util {
    namespace fs = std::filesystem;

    inline std::string findRepoRoot() {
        std::error_code ec;
        fs::path curr = fs::current_path(ec);
        if (ec) return ".";
        const fs::path start = curr;
        while (curr.has_parent_path()) {
            try {
                if (fs::exists(curr / "data" / "rules.xml") || fs::exists(curr / ".git")) {
                    return curr.string();
                }
            } catch (const fs::filesystem_error&) {
                break;
            }
            if (curr.parent_path() == curr) break;  // reached the filesystem root
            curr = curr.parent_path();
        }
        return start.string();
    }

    // Walks regular source files under root, pruning ignored directories, dot-directories,
    // nested git repositories, symlinks, and oversized files before descending into them.
    template <typename Callback>
    inline void forEachSourceFile(const fs::path& root,
                                  const std::vector<std::string>& ignoredDirs,
                                  const std::vector<std::string>& extensions,
                                  bool skipWorkspace,
                                  Callback&& onFile,
                                  uintmax_t maxFileBytes = 512 * 1024,
                                  size_t maxEntries = 50000,
                                  const std::atomic<bool>* cancel = nullptr) {
        std::error_code ec;
        if (!fs::is_directory(root, ec)) return;
        const fs::path workspaceDir = root / "workspace";
        auto isIgnoredName = [&](const std::string& name) {
            if (name.empty()) return false;
            if (name[0] == '.') return true;
            if (name == "build" || name == "node_modules" || name == "AppData" ||
                name == "OneDrive" || name == "venv" || name == "__pycache__") return true;
            for (const auto& dir : ignoredDirs) {
                if (!dir.empty() && name == dir) return true;
            }
            return false;
        };
        auto hasAllowedExt = [&](const fs::path& p) {
            const std::string ext = p.extension().string();
            for (const auto& allowed : extensions) {
                if (ext == allowed) return true;
            }
            return false;
        };

        fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
        fs::recursive_directory_iterator end;
        size_t visited = 0;
        while (!ec && it != end && visited < maxEntries) {
            if (cancel && cancel->load()) return;
            ++visited;
            const fs::path current = it->path();
            std::error_code entryEc;
            bool isReparse = it->is_symlink(entryEc);
#ifdef _WIN32
            if (!isReparse && !entryEc) {
                const unsigned long attrs = GetFileAttributesW(current.wstring().c_str());
                if (attrs != 0xFFFFFFFFUL && (attrs & 0x0400UL) != 0UL) {
                    isReparse = true;
                }
            }
#endif
            if (entryEc || isReparse) {
                it.disable_recursion_pending();
                it.increment(ec);
                continue;
            }
            if (it->is_directory(entryEc)) {
                const std::string name = current.filename().string();
                const bool isWs = skipWorkspace && current == workspaceDir;
                std::error_code gitEc;
                const bool nestedRepo = current != root && fs::exists(current / ".git", gitEc);
                if (isWs || isIgnoredName(name) || nestedRepo) {
                    it.disable_recursion_pending();
                }
                it.increment(ec);
                continue;
            }
            if (it->is_regular_file(entryEc) && !entryEc && hasAllowedExt(current)) {
                const auto sz = it->file_size(entryEc);
                if (!entryEc && sz <= maxFileBytes) {
                    onFile(current);
                }
            }
            it.increment(ec);
        }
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
