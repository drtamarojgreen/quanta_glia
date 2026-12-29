#ifndef GLIA_UTIL_APP_FILES_H
#define GLIA_UTIL_APP_FILES_H

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// glia's own files: the Taskbox, plans, workflows and templates, state, history, configurations,
// macros and settings. They are read and written here, and go to the disk, unless a store holds
// them, as the TissDB plugin does.
namespace glia::util::appfiles {

struct Store {
    std::function<bool(const std::filesystem::path&)> holds;
    // Each returns what went wrong, or "".
    std::function<std::string(const std::filesystem::path&, std::string& content, bool& exists)> read;
    std::function<std::string(const std::filesystem::path&, const std::string& content)> write;
    std::function<std::string(const std::filesystem::path&)> remove;
    // The names of the files directly in the directory.
    std::function<std::string(const std::filesystem::path&, std::vector<std::string>& names)> list;
    // Changes whenever the file is written.
    std::function<std::string(const std::filesystem::path&)> revision;
};

void setStore(Store store);
void clearStore();
bool held(const std::filesystem::path& path);

// Each: the store's when it holds the path, and the disk's otherwise. Returns what went wrong, or "".
// A file that isn't there is no problem for read: exists is false.
std::string read(const std::filesystem::path& path, std::string& content, bool& exists);
// Only when the store holds the path: the disk is written by the callers, as they write it.
std::string write(const std::filesystem::path& path, const std::string& content);
std::string append(const std::filesystem::path& path, const std::string& text);
std::string remove(const std::filesystem::path& path);
bool exists(const std::filesystem::path& path);
std::vector<std::string> list(const std::filesystem::path& directory);
std::string revision(const std::filesystem::path& path);

}

#endif
