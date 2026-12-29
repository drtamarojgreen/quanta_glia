#ifndef GLIA_APP_TISSDB_PLUGIN_H
#define GLIA_APP_TISSDB_PLUGIN_H

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// The TissDB plugin. While it is on, the data directory of its repository is read from a TissDB
// database, not from the files.
//
// Turning it on the first time installs TissDB: from a quanta_tissu checkout on this computer or
// from its repository, built, started on the port chosen, and given the data directory's files.
// Turning it off exports them back into the data directory, and keeps a SQL backup. Turning it
// on again restores such a backup, or installs it afresh.
namespace glia::app::tissdb_plugin {

extern const char* const kName;  // tissdb, as File > Plugins lists it

// Reads the settings, and with the plugin on, has glia's data files read from the database.
void useDatabase();

// What the plugin did on its own since glia started, such as starting the server or restoring
// the database, for the user to be told.
std::vector<std::string> takeNotices();

bool isOn();
// One line about it, for the Plugins list and glia tissdb status.
std::string describe();

struct Choice {
    std::string key;
    std::string label;
    std::string help;
};

// How the plugin asks the user, and tells them what it does.
class Conversation {
public:
    virtual ~Conversation() = default;
    // The key of the choice made, or "" to go back.
    virtual std::string choose(const std::string& title, const std::string& text, const std::vector<Choice>& choices) = 0;
    // What was typed, "" for the suggestion, or nothing to go back.
    virtual std::optional<std::string> ask(const std::string& title, const std::string& help, const std::string& suggested) = 0;
    // Before each step is done.
    virtual void step(int number, int total, const std::string& text) = 0;
    virtual void tell(const std::string& title, const std::string& text) = 0;
};

struct Outcome {
    bool changed = false;  // the plugin was turned on or off
    std::string problem;   // what stopped it, or ""
};

// repository: whose data directory goes into the database.
Outcome turnOn(Conversation& conversation, const std::filesystem::path& repository);
Outcome turnOff(Conversation& conversation);

}

#endif
