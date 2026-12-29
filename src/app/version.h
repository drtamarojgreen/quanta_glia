#ifndef GLIA_APP_VERSION_H
#define GLIA_APP_VERSION_H

#include <string>

namespace glia::app {

// As in CMakeLists.txt, rules.xml and cmake/glia.manifest. tests/bdd/test_version_bdd.py compares them.
constexpr const char* kVersion = "1.1.0";

// Only as the first argument: further on it can be a command's, as in sip test -- gcc --version.
inline bool asksForVersion(int argc, char** argv) {
    const bool asks = argc > 1 && std::string(argv[1]) == "--version";
    return asks;
}

}

#endif
