#include "data_files.h"

namespace glia::util::data {

namespace {
Source& current() {
    static Source source;
    return source;
}
}

void setSource(Source source) {
    current() = std::move(source);
}

std::optional<TableRead> records(const std::filesystem::path& file, const std::string& table) {
    if (!current()) return std::nullopt;
    return current()(file, table);
}

}
