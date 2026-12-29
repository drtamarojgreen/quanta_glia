#ifndef GLIA_UTIL_DATA_FILES_H
#define GLIA_UTIL_DATA_FILES_H

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

// Where glia reads a repository's data (data/qtl.xml, data/bypass.xml) from. From the files,
// unless a source holds them as records, as the TissDB plugin does.
namespace glia::util::data {

using Record = std::map<std::string, std::string>;

struct TableRead {
    std::string problem;          // why the records couldn't be read, or ""
    bool held = false;            // the source holds the file, and these are its records
    std::vector<Record> records;  // in their order
};

// Nothing for a file that the source doesn't hold, which is then read from the disk.
using Source = std::function<std::optional<TableRead>(const std::filesystem::path& file, const std::string& table)>;

void setSource(Source source);
// The records of a table for the file, or nothing to read the file as it is.
std::optional<TableRead> records(const std::filesystem::path& file, const std::string& table);

}

#endif
