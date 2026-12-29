#ifndef GLIA_UTIL_SIP_LEDGER_H
#define GLIA_UTIL_SIP_LEDGER_H

#include <filesystem>
#include <string>
#include <vector>

// sorrel_checkouts.md, where SORREL records the sips that are done. It has been written in
// three ways, and one file can have all of them:
//
//   - Artifacts: src/a.cpp              -   **`name` Sip:** What was done.      - card: name
//   - Measurement: count = 1                -   *Artifacts:* `src/a.cpp`           observation: count=1
//   - Observation: a_sip = 1, b_sip = 1     -   *Observation:* `count = 1`
namespace glia::util::sips {

struct Sip {
    int line = 0;
    std::string name;
    std::string summary;
    std::string artifacts;
    std::string measurement;
    std::string observation;
    std::string notes;
    // Only timed sips have these, as sorrel sip writes them. Older ones weren't timed.
    std::string started;
    std::string completed;
    std::string duration;
};

struct Ledger {
    std::vector<Sip> completed;  // in the order they were checked out
    int failed = 0;              // recorded as failed, or with a measurement of 0
};

Ledger parse(const std::string& content);

// The ledger of a directory: in tests/sdd, sdd, or the directory itself. Also by the name
// sorrel_checkout.md. An empty path if there is none.
std::filesystem::path find(const std::filesystem::path& directory);

}

#endif
