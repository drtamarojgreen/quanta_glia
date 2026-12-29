#include "user_files.h"
#include "app_files.h"
#include "fs_utils.h"
#include "string_utils.h"
#include "unicode.h"
#include <algorithm>
#include <fstream>
#include <system_error>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace glia::util {

namespace fs = std::filesystem;

namespace {
constexpr size_t kLongestName = 80;  // bytes

bool showable(const std::string& text) {
    for (size_t at = 0; at < text.size();) {
        const CodePoint point = codePointAt(text, at);
        if (!point.valid || unsafeToShow(point.value) || point.value == '\t') return false;
        at += point.size;
    }
    return true;
}

bool endsWith(const std::string& text, const std::string& end) {
    const bool longEnough = text.size() >= end.size();
    return longEnough && text.compare(text.size() - end.size(), end.size(), end) == 0;
}

// Creates the file, which mustn't exist, and writes to it.
bool createWith(const fs::path& path, const std::string& content) {
#ifdef _WIN32
    HANDLE file = CreateFileW(path.wstring().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool wrote = WriteFile(file, content.data(), static_cast<DWORD>(content.size()), &written, nullptr) != 0;
    const bool closed = CloseHandle(file) != 0;
    return wrote && closed && written == content.size();
#else
    const int file = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
    if (file < 0) return false;
    size_t done = 0;
    while (done < content.size()) {
        const auto count = ::write(file, content.data() + done, content.size() - done);
        if (count > 0) done += static_cast<size_t>(count);
        else if (count == 0 || errno != EINTR) break;
    }
    const bool closed = ::close(file) == 0;
    return closed && done == content.size();
#endif
}
}

fs::path namedFile(const fs::path& directory, const std::string& extension, const std::string& typed, std::string& problem) {
    problem.clear();
    const std::string text = trim(typed);
    if (text.empty() || !showable(text)) {
        problem = text.empty() ? "Enter a name" : "The name has characters that can't be used";
        return fs::path();
    }
    std::string name = endsWith(text, extension) ? text.substr(0, text.size() - extension.size()) : text;
    if (name.empty() || name[0] == '.' || name.size() > kLongestName || name.find_first_of("/\\<>:\"|?*") != std::string::npos) {
        problem = "The name has characters that can't be used";
        return fs::path();
    }
    return directory / (name + extension);
}

std::vector<std::string> savedNames(const fs::path& directory, const std::string& extension) {
    std::vector<std::string> names;
    // Kept in TissDB while its plugin is on.
    if (appfiles::held(directory / "_")) {
        for (const auto& file : appfiles::list(directory)) {
            if (file.size() > extension.size() && endsWith(file, extension) && showable(file)) {
                names.push_back(file.substr(0, file.size() - extension.size()));
            }
        }
        return names;
    }
    std::error_code error;
    for (fs::directory_iterator it(directory, error), end; !error && it != end; it.increment(error)) {
        std::error_code unreadable;
        if (!it->is_regular_file(unreadable)) continue;
        const std::string file = it->path().filename().string();
        if (file.size() > extension.size() && endsWith(file, extension) && showable(file)) {
            names.push_back(file.substr(0, file.size() - extension.size()));
        }
    }
    std::sort(names.begin(), names.end());
    return names;
}

std::string readUserFile(const fs::path& path, std::string& content, size_t limit) {
    content.clear();
    if (appfiles::held(path)) {
        bool exists = false;
        const std::string problem = appfiles::read(path, content, exists);
        if (!problem.empty()) return problem;
        if (!exists) return "No such file";
        if (content.size() > limit) {
            content.clear();
            return "The file is too large";
        }
        return "";
    }
    std::error_code error;
    const auto status = fs::status(path, error);
    if (error || !fs::exists(status)) return "No such file";
    if (fs::is_directory(status)) return "This is a directory";
    if (!fs::is_regular_file(status)) return "Unable to read the file";  // opening a pipe would wait
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) return "Unable to read the file";
    std::string data(limit + 1, '\0');
    file.read(&data[0], static_cast<std::streamsize>(data.size()));
    data.resize(static_cast<size_t>(file.gcount()));
    if (data.size() > limit) return "The file is too large";
    content = std::move(data);
    return "";
}

std::string writePrivately(const fs::path& path, const std::string& content) {
    if (appfiles::held(path)) return appfiles::write(path, content);
    const fs::path partial(path.string() + ".tmp");
    const std::string failed = "Unable to write " + path.string();
    std::error_code error;
    const auto left = fs::symlink_status(partial, error);
    // What a failed save left, or a planted link. Removing a link leaves its target alone.
    if (fs::exists(left)) {
        if (fs::is_directory(left) || !fs::remove(partial, error)) return failed;
    }
    if (!createWith(partial, content)) {
        fs::remove(partial, error);
        return failed;
    }
    fs::rename(partial, path, error);
    if (!error) return "";
    const std::string reason = error.message();
    fs::remove(partial, error);
    return failed + ": " + reason;
}

}
