#ifndef GLIA_UTIL_USER_FILES_H
#define GLIA_UTIL_USER_FILES_H

#include <filesystem>
#include <string>
#include <vector>

// Files that the user names, saves and loads. They can come from someone else.
namespace glia::util {

// Where a name is saved: directory/NAME + extension. It is only a name, as paths are resolved
// before this. Returns an empty path, and why, if it can't be used.
std::filesystem::path namedFile(const std::filesystem::path& directory, const std::string& extension,
                                const std::string& typed, std::string& problem);

// The names of the files with the extension in the directory, sorted.
std::vector<std::string> savedNames(const std::filesystem::path& directory, const std::string& extension);

// Reads a regular file of no more than limit bytes. Returns what went wrong, or "".
std::string readUserFile(const std::filesystem::path& path, std::string& content, size_t limit);

// Replaces the file with one that only the owner can read, by way of a file created beside
// it, so that neither a failure nor a planted link damages anything. Returns what went
// wrong, or "".
std::string writePrivately(const std::filesystem::path& path, const std::string& content);

}

#endif
