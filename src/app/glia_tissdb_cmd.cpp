#include "glia_tissdb_cmd.h"
#include "tissdb_plugin.h"
#include "../util/fs_utils.h"
#include "../util/string_utils.h"
#include "../util/tissdb_client.h"
#include "../util/tissdb_service.h"
#include "../util/tissdb_store.h"
#include <filesystem>
#include <iostream>
#include <map>

namespace glia::app {

namespace tissdb = glia::util::tissdb;
using glia::core::ExitCode;
using glia::util::trim;

namespace {
const char* const kUsage =
    "Usage: tissdb [status|on|off|restart] [--source=local|repository] [--path=DIR] [--port=N] [--restore|--new] [--backup=N] [--yes]";

// Answers the questions from the options where they give them, once each, and from the terminal
// otherwise. At the end of the input, the user has gone back.
class TerminalConversation : public tissdb_plugin::Conversation {
public:
    TerminalConversation(std::map<std::string, std::string> choices, std::map<std::string, std::string> answers, bool yes)
        : m_choices(std::move(choices)), m_answers(std::move(answers)), m_yes(yes) {}

    std::string choose(const std::string& title, const std::string& text, const std::vector<tissdb_plugin::Choice>& choices) override {
        std::cout << "\n== " << title << " ==\n" << text << "\n";
        std::string keys;
        for (const auto& choice : choices) {
            std::cout << "  [" << choice.key << "] " << choice.label << ": " << choice.help << "\n";
            keys += (keys.empty() ? "" : "/") + choice.key;
        }
        std::string answer = take(m_choices, title);
        if (answer.empty() && m_yes) {
            for (const auto& choice : choices) {
                if (choice.key == "y" || choice.key == "1") answer = choice.key;
            }
        }
        if (!answer.empty()) {
            std::cout << "Choice: " << answer << "\n";
            return answer;
        }
        while (true) {
            std::cout << "Choose [" << keys << "]: " << std::flush;
            std::string line;
            if (!std::getline(std::cin, line)) {
                std::cout << "\n";
                return "";
            }
            line = trim(line);
            for (const auto& choice : choices) {
                if (choice.key == line) return line;
            }
        }
    }

    std::optional<std::string> ask(const std::string& title, const std::string& help, const std::string& suggested) override {
        std::cout << "\n== " << title << " ==\n" << help << "\n";
        const std::string answer = take(m_answers, title);
        if (!answer.empty()) {
            std::cout << "Answer: " << answer << "\n";
            return answer;
        }
        if (m_yes && !suggested.empty()) {
            std::cout << "Answer: " << suggested << "\n";
            return std::string();
        }
        std::cout << (suggested.empty() ? std::string("> ") : "[" + suggested + "] > ") << std::flush;
        std::string line;
        if (!std::getline(std::cin, line)) {
            std::cout << "\n";
            return std::nullopt;
        }
        return line;
    }

    void step(int number, int total, const std::string& text) override {
        std::cout << "\nStep " << number << " of " << total << ": " << text << "..." << std::endl;
    }

    void tell(const std::string& title, const std::string& text) override {
        std::cout << "\n== " << title << " ==\n" << text << std::endl;
    }

private:
    static std::string take(std::map<std::string, std::string>& from, const std::string& key) {
        const auto found = from.find(key);
        if (found == from.end()) return "";
        const std::string value = found->second;
        from.erase(found);
        return value;
    }

    std::map<std::string, std::string> m_choices;
    std::map<std::string, std::string> m_answers;
    bool m_yes;
};

glia::core::CommandResult status() {
    tissdb::Settings settings;
    const std::string problem = tissdb::loadSettings(settings);
    if (!problem.empty()) return {ExitCode::InternalFailure, problem};
    std::cout << "TissDB plugin: " << tissdb_plugin::describe() << "\n";
    std::cout << "tissdb_plugin_on = " << (settings.on ? 1 : 0) << "\n";
    std::cout << "tissdb_installed = " << (settings.installed ? 1 : 0) << "\n";
    std::cout << "tissdb_port = " << settings.port << "\n";
    std::cout << "tissdb_backups = " << tissdb::backups().size() << "\n";
    if (!settings.on) return {ExitCode::Success, ""};
    const tissdb::Client client(settings.port);
    const std::string down = client.health();
    std::cout << "tissdb_server_answers = " << (down.empty() ? 1 : 0) << "\n";
    if (!down.empty()) return {ExitCode::Success, "The server isn't running. glia starts it when it next reads the data"};
    tissdb::Counts counts;
    const std::string unreadable = tissdb::countFiles(client, counts);
    if (!unreadable.empty()) return {ExitCode::InternalFailure, unreadable};
    std::cout << "tissdb_files = " << counts.files << "\n";
    std::cout << "tissdb_tables = " << counts.collections << "\n";
    std::cout << "tissdb_records = " << counts.records << "\n";
    return {ExitCode::Success, ""};
}

// Writes a backup, stops the server, puts a newer build in its place and starts it again, with
// its records. What install.sh --with-tissdb does when the plugin is on already.
glia::core::CommandResult restart() {
    tissdb::Settings settings;
    std::string problem = tissdb::loadSettings(settings);
    if (!problem.empty()) return {ExitCode::InternalFailure, problem};
    if (!settings.on) return {ExitCode::UsageError, "The TissDB plugin is off. Turn it on with glia tissdb on"};
    std::cout << "Step 1 of 4: Write a SQL backup..." << std::endl;
    const tissdb::Client client(settings.port);
    std::string notice;
    problem = tissdb::ensureServing(settings, notice);
    if (!notice.empty()) std::cout << notice << "\n";
    const auto backup = tissdb::newBackupFile();
    tissdb::Counts counts;
    if (problem.empty()) problem = tissdb::writeSqlBackup(client, backup, counts);
    if (!problem.empty()) return {ExitCode::InternalFailure, problem};
    std::cout << "  " << backup.string() << ": " << counts.records << " records\n";
    std::cout << "Step 2 of 4: Stop the server..." << std::endl;
    problem = tissdb::stopServer(settings);
    if (!problem.empty()) return {ExitCode::InternalFailure, problem};
    std::cout << "Step 3 of 4: Use the newest build..." << std::endl;
    namespace fs = std::filesystem;
    std::error_code error;
    const fs::path built = tissdb::home() / "build" / settings.binary.filename();
    if (fs::is_regular_file(built, error) && !fs::equivalent(built, settings.binary, error)) {
        const bool newer = !fs::exists(settings.binary, error) || fs::last_write_time(built, error) > fs::last_write_time(settings.binary, error);
        if (newer) {
            fs::copy_file(built, settings.binary, fs::copy_options::overwrite_existing, error);
            if (error) return {ExitCode::InternalFailure, "Unable to replace " + settings.binary.string() + ": " + error.message()};
            std::cout << "  " << built.string() << " -> " << settings.binary.string() << "\n";
        } else {
            std::cout << "  The server is the newest build already\n";
        }
    }
    std::cout << "Step 4 of 4: Start the server..." << std::endl;
    problem = tissdb::ensureServing(settings, notice);
    if (!notice.empty()) std::cout << "  " << notice << "\n";
    if (!problem.empty()) return {ExitCode::InternalFailure, problem};
    problem = tissdb::countFiles(client, counts);
    if (!problem.empty()) return {ExitCode::InternalFailure, problem};
    return {ExitCode::Success, "TissDB restarted on port " + std::to_string(settings.port) + " with " + std::to_string(counts.records) + " records"};
}
}

const char* const TissdbCommand::kName = "tissdb";

std::string TissdbCommand::name() const {
    const std::string name = kName;
    return name;
}

std::string TissdbCommand::description() const {
    const std::string text = "Keep the data directory in a TissDB database: status, on, off or restart";
    return text;
}

glia::core::CommandResult TissdbCommand::execute(const std::vector<std::string>& args) {
    const std::string action = args.size() > 1 ? args[1] : "status";
    const bool known = action == "status" || action == "on" || action == "off" || action == "restart";
    if (args.size() > 2 || !known) return {ExitCode::UsageError, kUsage};
    std::map<std::string, std::string> choices, answers;
    bool yes = false;
    for (const auto& [option, value] : m_options) {
        if (option == "--yes" || option == "-y") yes = true;
        else if (option == "--source" && (value == "local" || value == "repository")) choices["TissDB: Source"] = value.substr(0, 1);
        else if (option == "--path" && !value.empty()) answers["TissDB: Local source"] = value;
        else if (option == "--port" && !value.empty()) answers["TissDB: Port"] = value;
        else if (option == "--restore" && value.empty()) choices["TissDB: Turn On"] = "r";
        else if (option == "--new" && value.empty()) choices["TissDB: Turn On"] = "n";
        else if (option == "--backup" && !value.empty()) choices["TissDB: Restore"] = value;
        else return {ExitCode::UsageError, kUsage};
    }
    if (action == "status") return status();
    if (action == "restart") return restart();

    TerminalConversation conversation(choices, answers, yes);
    const auto outcome = action == "on" ? tissdb_plugin::turnOn(conversation, glia::util::findRepoRoot())
                                        : tissdb_plugin::turnOff(conversation);
    if (!outcome.problem.empty()) return {ExitCode::InternalFailure, "The TissDB plugin wasn't turned " + action};
    if (!outcome.changed) return {ExitCode::Success, "Nothing was changed"};
    // What this run of glia writes next, such as its history, goes where the plugin now keeps it.
    tissdb_plugin::useDatabase();
    return {ExitCode::Success, "The TissDB plugin is " + action};
}

}
