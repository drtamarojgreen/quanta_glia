#ifndef SORREL_SDD_UTIL_SANDBOX_H
#define SORREL_SDD_UTIL_SANDBOX_H

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <string>
#include <system_error>

namespace Sorrel::Sdd::Util {

// The cards write fixtures, ledgers and settings, and remove them by name. So they run on a
// private copy of the repository, with a home and a temporary directory of its own: the real
// tree and ~/.glia are never written, and two runs can't meet. There is nothing to type, either.
class Sandbox {
public:
    Sandbox() {
        namespace fs = std::filesystem;
        m_original = fs::current_path();
        std::random_device random;
        m_root = fs::temp_directory_path() / ("sorrel_sdd_" + std::to_string(random()) + std::to_string(random()));
        if (!fs::create_directory(m_root)) throw std::runtime_error("Unable to make a directory for the SDD run");
        fs::permissions(m_root, fs::perms::owner_all);
        const fs::path tree = m_root / "repo";
        const fs::path home = m_root / "home";
        const fs::path temporary = m_root / "tmp";
        for (const auto& directory : {tree, home, temporary}) fs::create_directory(directory);
        copyTree(m_original, tree);

        std::error_code error;
        const fs::path rules = tree / "data" / "rules.xml";
        if (fs::is_regular_file(rules, error)) fs::copy_file(rules, home / "rules.xml");
        else copyInstalledRules(home / "rules.xml");

        setVariable("GLIA_HOME", home.string());
        for (const char* name : {"TMPDIR", "TMP", "TEMP"}) setVariable(name, temporary.string());
        // Not the repository that a temporary directory could be inside.
        setVariable("GIT_CEILING_DIRECTORIES", m_root.string());
        fs::current_path(tree);
#ifdef _WIN32
        const char* nothing = "NUL";
        const int made = std::system("git init -q > NUL 2>&1");
#else
        const char* nothing = "/dev/null";
        const int made = std::system("git init -q > /dev/null 2>&1");
#endif
        if (made != 0) std::cerr << "git init didn't work in the SDD copy" << std::endl;
        if (!std::freopen(nothing, "r", stdin)) std::cerr << "Unable to close the SDD run's input" << std::endl;
    }

    ~Sandbox() {
        std::error_code error;
        std::filesystem::current_path(m_original, error);
        // git's objects are read-only, which keeps Windows from removing them.
        for (std::filesystem::recursive_directory_iterator it(m_root, error), end; !error && it != end; it.increment(error)) {
            std::error_code ignored;
            if (!it->is_symlink(ignored)) {
                std::filesystem::permissions(it->path(), std::filesystem::perms::owner_write, std::filesystem::perm_options::add, ignored);
            }
        }
        std::filesystem::remove_all(m_root, error);
    }

    Sandbox(const Sandbox&) = delete;
    Sandbox& operator=(const Sandbox&) = delete;

private:
    static void setVariable(const char* name, const std::string& value) {
#ifdef _WIN32
        _putenv_s(name, value.c_str());
#else
        setenv(name, value.c_str(), 1);
#endif
    }

    static void copyInstalledRules(const std::filesystem::path& to) {
        const char* given = std::getenv("GLIA_HOME");
        const char* user = std::getenv("HOME");
#ifdef _WIN32
        if (!user) user = std::getenv("USERPROFILE");
#endif
        std::filesystem::path from;
        if (given && *given) from = given;
        else if (user) from = std::filesystem::path(user) / ".glia";
        std::error_code error;
        from /= "rules.xml";
        if (std::filesystem::is_regular_file(from, error)) std::filesystem::copy_file(from, to, error);
    }

    // What the scans of glia read. They pass over dot directories, nested repositories and build output.
    void copyTree(const std::filesystem::path& from, const std::filesystem::path& to) const {
        namespace fs = std::filesystem;
        constexpr std::uintmax_t largest = 8 * 1024 * 1024;
        std::error_code error;
        for (fs::directory_iterator it(from, fs::directory_options::skip_permission_denied, error), end; !error && it != end; it.increment(error)) {
            const fs::path path = it->path();
            const std::string name = path.filename().string();
            std::error_code entryError;
            if (it->is_symlink(entryError) || path == m_root) continue;
            if (it->is_directory(entryError)) {
                if (name[0] == '.' || fs::exists(path / ".git", entryError)) continue;
                bool output = false;
                for (const char* skipped : {"build", "node_modules", "venv", "__pycache__"}) output = output || name == skipped;
                if (from == m_original) {
                    for (const char* skipped : {"workspace", "knowledge_base", "repo_cache", "repo_archive"}) output = output || name == skipped;
                }
                if (from == m_original / "tests" / "sdd" && name == "bin") output = true;
                if (output) continue;
                fs::create_directory(to / name);
                copyTree(path, to / name);
            } else if (it->is_regular_file(entryError)) {
                // What a run of glia leaves at the root would change what the cards measure.
                if (from == m_original && (name == "state.json" || name == "audit.ledger")) continue;
                if (it->file_size(entryError) > largest || entryError) continue;
                fs::copy_file(path, to / name, entryError);
                if (entryError) throw std::runtime_error("Unable to copy " + path.string() + " for the SDD run");
            }
        }
    }

    std::filesystem::path m_original;
    std::filesystem::path m_root;
};

}

#endif
