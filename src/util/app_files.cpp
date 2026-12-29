#include "app_files.h"
#include <algorithm>
#include <fstream>
#include <iterator>
#include <system_error>

namespace glia::util::appfiles {

namespace fs = std::filesystem;

namespace {
Store& current() {
    static Store store;
    return store;
}

bool storeHolds(const fs::path& path) {
    const bool holds = current().holds && current().holds(path);
    return holds;
}
}

void setStore(Store store) {
    current() = std::move(store);
}

void clearStore() {
    current() = Store();
}

bool held(const fs::path& path) {
    const bool holds = storeHolds(path);
    return holds;
}

std::string read(const fs::path& path, std::string& content, bool& exists) {
    content.clear();
    exists = false;
    if (storeHolds(path)) return current().read(path, content, exists);
    std::error_code error;
    if (!fs::is_regular_file(path, error)) return "";
    std::ifstream file(path, std::ios::binary);
    if (!file) return "Unable to read " + path.string();
    content.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    exists = true;
    return file.bad() ? "Unable to read " + path.string() : "";
}

std::string write(const fs::path& path, const std::string& content) {
    if (!storeHolds(path)) return "Not held: " + path.string();
    return current().write(path, content);
}

std::string append(const fs::path& path, const std::string& text) {
    if (!storeHolds(path)) {
        std::ofstream out(path, std::ios::app | std::ios::binary);
        out << text;
        return out ? "" : "Unable to write " + path.string();
    }
    std::string content;
    bool there = false;
    std::string problem = current().read(path, content, there);
    if (problem.empty()) problem = current().write(path, content + text);
    return problem;
}

std::string remove(const fs::path& path) {
    if (storeHolds(path)) return current().remove(path);
    std::error_code error;
    fs::remove(path, error);
    return error ? "Unable to remove " + path.string() + ": " + error.message() : "";
}

bool exists(const fs::path& path) {
    if (!storeHolds(path)) {
        std::error_code error;
        return fs::exists(path, error);
    }
    std::string content;
    bool there = false;
    const std::string problem = current().read(path, content, there);
    return problem.empty() && there;
}

std::vector<std::string> list(const fs::path& directory) {
    std::vector<std::string> names;
    // A file of the directory is held when the directory is.
    if (storeHolds(directory / "_")) {
        current().list(directory, names);
        return names;
    }
    std::error_code error;
    for (fs::directory_iterator it(directory, error), end; !error && it != end; it.increment(error)) {
        if (it->is_regular_file()) names.push_back(it->path().filename().string());
    }
    std::sort(names.begin(), names.end());
    return names;
}

std::string revision(const fs::path& path) {
    if (storeHolds(path)) return current().revision(path);
    std::error_code error;
    const auto when = fs::last_write_time(path, error);
    return error ? std::string() : std::to_string(when.time_since_epoch().count());
}

}
