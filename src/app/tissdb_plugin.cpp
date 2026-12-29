#include "tissdb_plugin.h"
#include "../util/app_files.h"
#include "../util/data_files.h"
#include "../util/http_client.h"
#include "../util/fs_utils.h"
#include "../util/programs.h"
#include "../util/string_utils.h"
#include "../util/tissdb_client.h"
#include "../util/tissdb_service.h"
#include "../util/tissdb_store.h"
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <set>
#include <sstream>
#include <system_error>

namespace glia::app::tissdb_plugin {

const char* const kName = "tissdb";

namespace fs = std::filesystem;
namespace tissdb = glia::util::tissdb;
namespace data = glia::util::data;

namespace {
std::vector<std::string>& notices() {
    static std::vector<std::string> list;
    return list;
}

fs::path normal(const fs::path& path) {
    std::error_code error;
    const fs::path absolute = fs::absolute(path, error);
    const fs::path resolved = fs::weakly_canonical(error ? path : absolute, error);
    return error ? absolute.lexically_normal() : resolved;
}

// The path in the directory, or "" if it isn't in it.
std::string inside(const fs::path& path, const fs::path& directory) {
    const auto differs = std::mismatch(directory.begin(), directory.end(), path.begin(), path.end());
    if (differs.first != directory.end() || differs.second == path.end()) return "";
    return path.lexically_relative(directory).generic_u8string();
}

// Whether the server was made ready during this run of glia, and why it couldn't be.
struct Serving {
    bool checked = false;
    std::string problem;
    std::vector<tissdb::Row> files;  // glia_files: what the database holds
};

// The first time glia reads what the plugin keeps, the server is made ready.
std::string ready(const tissdb::Settings& settings, Serving& serving) {
    if (!serving.checked) {
        std::string notice;
        serving.problem = tissdb::ensureServing(settings, notice);
        serving.checked = true;
        if (!notice.empty()) notices().push_back(notice);
    }
    return serving.problem;
}

// Where glia's own files are kept: $GLIA_HOME, but for its rules, its plugins, TissDB's own
// files, programs, translations, archives and the plans' coordination files, and the state and
// audit ledger of the repository whose data the plugin keeps.
std::string ownKey(const fs::path& path, const fs::path& home, const fs::path& repository) {
    const fs::path full = normal(path);
    std::string relative = inside(full, home);
    if (!relative.empty()) {
        const std::string first = relative.substr(0, relative.find('/'));
        static const std::set<std::string> kept = {"plugins", "tissdb", "bin", "locales", "archive", "collab"};
        if (relative.rfind("rules.xml", 0) == 0 || (relative.find('/') != std::string::npos && kept.count(first))) return "";
        return "~home/" + relative;
    }
    relative = inside(full, repository);
    if (relative == "state.json" || relative == "audit.ledger") return "~repo/" + relative;
    return "";
}

// glia's own files on the disk, by their keys. The folders that aren't kept aren't looked in.
std::vector<std::pair<std::string, fs::path>> ownFilesOnDisk(const fs::path& home, const fs::path& repository) {
    std::vector<std::pair<std::string, fs::path>> files;
    std::error_code error;
    for (fs::recursive_directory_iterator it(home, fs::directory_options::skip_permission_denied, error), end; !error && it != end;
         it.increment(error)) {
        if (it->is_symlink()) continue;
        if (it->is_directory()) {
            if (ownKey(it->path() / "_", home, repository).empty()) it.disable_recursion_pending();
            continue;
        }
        const std::string name = it->path().filename().string();
        if (!it->is_regular_file() || name.find(".tmp") != std::string::npos) continue;  // what a save left
        const std::string key = ownKey(it->path(), home, repository);
        if (!key.empty()) files.emplace_back(key, it->path());
    }
    for (const char* name : {"state.json", "audit.ledger"}) {
        if (fs::is_regular_file(repository / name, error)) files.emplace_back(std::string("~repo/") + name, repository / name);
    }
    return files;
}

// Where a kept file goes on the disk, or nothing for a key that would leave its folder.
fs::path diskPathOf(const std::string& key, const fs::path& home, const fs::path& repository) {
    const bool ofHome = key.rfind("~home/", 0) == 0;
    const std::string relative = key.substr(6);  // after ~home/ or ~repo/
    const fs::path path = fs::u8path(relative);
    for (const auto& part : path) {
        if (part == ".." || part == ".") return fs::path();
    }
    if (relative.empty() || path.is_absolute() || path.has_root_name()) return fs::path();
    return (ofHome ? home : repository) / path;
}

std::string importOwnFiles(const tissdb::Client& client, const fs::path& home, const fs::path& repository, int& count) {
    count = 0;
    for (const auto& [key, path] : ownFilesOnDisk(home, repository)) {
        std::ifstream in(path, std::ios::binary);
        const std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (in.bad()) return "Unable to read " + path.string();
        const std::string problem = tissdb::storeFile(client, key, content);
        if (!problem.empty()) return problem;
        ++count;
    }
    return "";
}

// Each of glia's own files that the database holds, written back where it was.
std::string exportOwnFiles(const tissdb::Client& client, const fs::path& home, const fs::path& repository, int& count) {
    count = 0;
    std::vector<std::string> keys;
    std::string problem = tissdb::listFiles(client, "~", keys);
    if (!problem.empty()) return problem;
    for (const auto& key : keys) {
        const fs::path target = diskPathOf(key, home, repository);
        if (target.empty()) return "The database has a file of glia's that would be outside its folder: " + key;
        std::string content;
        bool exists = false;
        long long revision = 0;
        problem = tissdb::loadFile(client, key, content, exists, revision);
        if (!problem.empty()) return problem;
        std::error_code error;
        fs::create_directories(target.parent_path(), error);
        const fs::path partial = target.string() + ".tissdb-export";
        {
            std::ofstream out(partial, std::ios::binary | std::ios::trunc);
            out << content;
            if (!out) return "Unable to write " + partial.string();
        }
        fs::rename(partial, target, error);
        if (error) return "Unable to replace " + target.string() + ": " + error.message();
        ++count;
    }
    return "";
}

// The live backup, written after each change of glia's own files, as TissDB doesn't keep records
// over a restart. It is the newest backup, and restored into a server that glia starts.
void keepBackup(const tissdb::Client& client) {
    tissdb::Counts counts;
    const std::string problem = tissdb::writeSqlBackup(client, tissdb::backupDirectory() / "live.sql", counts);
    if (!problem.empty()) notices().push_back("The live backup couldn't be written: " + problem);
}
}

void useDatabaseForOwnFiles(const tissdb::Settings& settings, const std::shared_ptr<Serving>& serving);

void useDatabase() {
    tissdb::Settings settings;
    const std::string problem = tissdb::loadSettings(settings);
    if (!problem.empty()) {
        notices().push_back("The TissDB plugin's settings can't be read: " + problem);
        return;
    }
    glia::util::appfiles::clearStore();
    if (!settings.on || settings.repository.empty()) return;
    const fs::path directory = normal(settings.repository / "data");
    auto serving = std::make_shared<Serving>();
    useDatabaseForOwnFiles(settings, serving);
    data::setSource([settings, directory, serving](const fs::path& path, const std::string& table) -> std::optional<data::TableRead> {
        const std::string relative = inside(normal(path), directory);
        if (relative.empty()) return std::nullopt;
        data::TableRead read;
        read.held = true;
        const tissdb::Client client(settings.port);
        if (serving->files.empty() && ready(settings, *serving).empty()) {
            serving->problem = tissdb::readTable(client, "glia_files", serving->files);
        }
        if (!serving->problem.empty()) {
            read.problem = "The TissDB plugin keeps " + relative + ", and: " + serving->problem;
            return read;
        }
        // A file that the database hasn't got isn't there, as the database is where the data is.
        const std::string wanted = table.rfind("qtl_", 0) == 0 ? "qtl" : table == "bypasses" ? "bypass" : "";
        for (const auto& file : serving->files) {
            if (file.at("path") != relative) continue;
            if (file.at("format") != wanted) {
                read.problem = "The TissDB plugin keeps " + relative + " as " + file.at("format") + " records, not as " + table;
                return read;
            }
            std::vector<tissdb::Row> rows;
            const std::string failure = tissdb::readTable(client, table, rows);
            if (!failure.empty()) read.problem = "The TissDB plugin couldn't read " + table + ": " + failure;
            read.records.assign(rows.begin(), rows.end());
        }
        return read;
    });
}

void useDatabaseForOwnFiles(const tissdb::Settings& settings, const std::shared_ptr<Serving>& serving) {
    const fs::path home = normal(glia::util::gliaHome());
    const fs::path repository = normal(settings.repository);
    const tissdb::Client client(settings.port);
    glia::util::appfiles::Store store;
    store.holds = [home, repository](const fs::path& path) {
        const bool held = !ownKey(path, home, repository).empty();
        return held;
    };
    store.read = [=](const fs::path& path, std::string& content, bool& exists) {
        exists = false;
        std::string problem = ready(settings, *serving);
        long long revision = 0;
        if (problem.empty()) problem = tissdb::loadFile(client, ownKey(path, home, repository), content, exists, revision);
        return problem.empty() ? problem : "The TissDB plugin keeps " + path.string() + ", and: " + problem;
    };
    store.write = [=](const fs::path& path, const std::string& content) {
        std::string problem = ready(settings, *serving);
        if (problem.empty()) problem = tissdb::storeFile(client, ownKey(path, home, repository), content);
        if (problem.empty()) keepBackup(client);
        return problem.empty() ? problem : "The TissDB plugin keeps " + path.string() + ", and: " + problem;
    };
    store.remove = [=](const fs::path& path) {
        std::string problem = ready(settings, *serving);
        if (problem.empty()) problem = tissdb::removeFile(client, ownKey(path, home, repository));
        if (problem.empty()) keepBackup(client);
        return problem;
    };
    store.list = [=](const fs::path& directory, std::vector<std::string>& names) {
        names.clear();
        std::string problem = ready(settings, *serving);
        const std::string prefix = ownKey(directory / "_", home, repository);
        std::vector<std::string> keys;
        if (problem.empty()) problem = tissdb::listFiles(client, prefix.substr(0, prefix.size() - 1), keys);
        for (const auto& key : keys) {
            const std::string name = key.substr(prefix.size() - 1);
            if (!name.empty() && name.find('/') == std::string::npos) names.push_back(name);
        }
        return problem;
    };
    store.revision = [=](const fs::path& path) {
        bool exists = false;
        long long revision = 0;
        if (!ready(settings, *serving).empty()) return std::string();
        tissdb::fileRevision(client, ownKey(path, home, repository), revision, exists);
        return exists ? std::to_string(revision) : std::string();
    };
    glia::util::appfiles::setStore(store);
}

std::vector<std::string> takeNotices() {
    std::vector<std::string> taken;
    taken.swap(notices());
    return taken;
}


// ------------------------------------------------------------ turning it on and off ---
namespace {
using glia::util::trim;

#ifdef _WIN32
const char* const kServerName = "tissdb.exe";
#else
const char* const kServerName = "tissdb";
#endif

std::string plural(int count, const std::string& one, const std::string& many) {
    const auto result = std::to_string(count) + " " + (count == 1 ? one : many);
    return result;
}

std::string lastLines(const std::string& text, size_t count) {
    std::vector<std::string> lines;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        if (!trim(line).empty()) lines.push_back(trim(line));
    }
    std::string kept;
    for (size_t i = lines.size() > count ? lines.size() - count : 0; i < lines.size(); ++i) kept += "\n  " + lines[i];
    return kept;
}

// The top of a quanta_tissu checkout, given it or its tissdb directory. "" if it isn't one.
fs::path checkoutAt(const fs::path& typed) {
    std::error_code error;
    for (const fs::path& candidate : {typed, typed.parent_path()}) {
        if (candidate.empty()) continue;
        const bool whole = fs::is_regular_file(candidate / "tissdb" / "Makefile", error) &&
                           fs::is_regular_file(candidate / "tissdb" / "main.cpp", error) &&
                           fs::is_directory(candidate / "quanta_tissu", error);
        if (whole) return normal(candidate);
    }
    return fs::path();
}

// A checkout beside the repository or in the home directory, to suggest.
fs::path nearbyCheckout(const fs::path& repository) {
    std::vector<fs::path> places;
    const fs::path home(glia::util::expandUser("~"));
    for (const fs::path& parent : {repository.parent_path(), home, home / "src", home / "Uploads", home / "Downloads"}) {
        for (const char* name : {"quanta_tissu", "quanta_tissu-main", "quanta-tissu"}) places.push_back(parent / name);
    }
    for (const auto& place : places) {
        const fs::path found = checkoutAt(place);
        if (!found.empty()) return found;
    }
    return fs::path();
}

// Whether anything answers on the port.
bool portTaken(int port) {
    glia::util::http::Request request;
    request.port = port;
    request.timeoutMs = 1500;
    request.path = "/_health";
    const auto response = glia::util::http::send(request);
    return response.problem.find("Unable to connect") == std::string::npos;
}

std::string makeProgram() {
    for (const char* name : {"make", "mingw32-make", "gmake"}) {
        glia::util::Invocation probe;
        probe.program = name;
        probe.arguments = {"--version"};
        if (glia::util::run(probe).exitCode == 0) return name;
    }
    return "";
}

std::string describeBackup(const fs::path& file) {
    std::error_code error;
    const auto bytes = fs::file_size(file, error);
    std::ifstream in(file);
    std::string created;
    int records = 0;
    for (std::string line; std::getline(in, line);) {
        if (line.rfind("-- Created: ", 0) == 0) created = line.substr(12);
        if (line.rfind("  (", 0) == 0) ++records;  // one record a line, in the INSERTs
    }
    std::string text = file.filename().string() + " (";
    if (!created.empty()) text += created + ", ";
    text += plural(records, "record", "records") + ", " + std::to_string(error ? 0 : bytes) + " bytes)";
    return text;
}

// What each of the installer's steps does, for the overview and as they are done.
const std::vector<std::string>& installSteps() {
    static const std::vector<std::string> steps = {
        "Get the TissDB source",
        "Build the TissDB server (a few minutes)",
        "Start the server",
        "Read the data directory's files, and glia's own, into records of TissDB tables",
        "Write a first SQL backup of the database",
        "Turn the plugin on: glia reads its data from TissDB",
    };
    return steps;
}

struct Installer {
    Conversation& talk;
    tissdb::Settings settings;
    fs::path repository;
    fs::path checkout;
    int stepNumber = 0;

    int total() const { const auto result = static_cast<int>(installSteps().size()); return result; }
    void next() {
        ++stepNumber;
        talk.step(stepNumber, total(), installSteps()[static_cast<size_t>(stepNumber - 1)]);
    }

    // Asks where TissDB comes from. False to go back.
    bool chooseSource() {
        const std::string where = talk.choose(
            "TissDB: Source",
            "Where should TissDB come from?\n\n"
            "Local: a quanta_tissu checkout on this computer. It is built there, and nothing in it is changed.\n"
            "Repository: a copy cloned from " + std::string(tissdb::kRepositoryUrl) + " into " + (tissdb::home() / "src").string() + ". It needs git and the network.",
            {{"l", "Local", "Build TissDB from a quanta_tissu checkout on this computer."},
             {"r", "Repository", "Clone quanta_tissu from GitHub and build TissDB from it."},
             {"c", "Cancel", "Go back. Nothing is installed."}});
        if (where == "l") {
            settings.source = "local";
            const fs::path suggested = nearbyCheckout(repository);
            while (true) {
                const auto typed = talk.ask("TissDB: Local source",
                                            "The quanta_tissu checkout (the directory with tissdb/ and quanta_tissu/ in it)." +
                                                std::string(suggested.empty() ? "" : " Blank is " + suggested.string() + "."),
                                            suggested.string());
                if (!typed) return false;
                const std::string given = trim(*typed).empty() ? suggested.string() : trim(*typed);
                checkout = given.empty() ? fs::path() : checkoutAt(fs::u8path(glia::util::expandUser(given)));
                if (!checkout.empty()) break;
                talk.tell("TissDB: Local source", "That isn't a quanta_tissu checkout: " + (given.empty() ? std::string("nothing was given") : given) +
                                                      "\nIt needs tissdb/Makefile, tissdb/main.cpp and quanta_tissu/.");
            }
            settings.sourcePath = checkout;
            return true;
        }
        if (where == "r") {
            settings.source = "repository";
            checkout = tissdb::home() / "src";
            settings.sourcePath = checkout;
            return true;
        }
        return false;
    }

    // Asks for the port. False to go back.
    bool choosePort() {
        std::string problem;
        while (true) {
            const std::string help = (problem.empty() ? "" : problem + "\n") + "The port TissDB listens on, on this computer only (127.0.0.1). Blank is " +
                                     std::to_string(tissdb::kDefaultPort) + ".";
            const auto typed = talk.ask("TissDB: Port", help, std::to_string(tissdb::kDefaultPort));
            if (!typed) return false;
            const std::string given = trim(*typed).empty() ? std::to_string(tissdb::kDefaultPort) : trim(*typed);
            const int port = std::atoi(given.c_str());
            if (std::to_string(port) != given || !tissdb::validPort(port)) {
                problem = given + " isn't a port. Give a number from 1024 to 65535.";
                continue;
            }
            if (portTaken(port)) {
                problem = "Something already listens on port " + given + ". Choose another.";
                continue;
            }
            settings.port = port;
            return true;
        }
    }

    std::string getSource() {
        next();
        if (settings.source == "local") return "";  // built where it is
        std::error_code error;
        const fs::path fresh = tissdb::home() / "src.new";
        fs::remove_all(fresh, error);
        fs::create_directories(tissdb::home(), error);
        glia::util::Invocation clone;
        clone.program = "git";
        clone.arguments = {"clone", "--depth", "1", tissdb::kRepositoryUrl, fresh.string()};
        const auto cloned = glia::util::run(clone);
        if (cloned.exitCode != 0) {
            fs::remove_all(fresh, error);
            return "git couldn't clone " + std::string(tissdb::kRepositoryUrl) + ":" + lastLines(cloned.errors + cloned.output, 6);
        }
        if (checkoutAt(fresh).empty()) return "The repository that was cloned isn't a quanta_tissu checkout";
        fs::remove_all(checkout, error);
        fs::rename(fresh, checkout, error);
        if (error) return "Unable to move the clone to " + checkout.string() + ": " + error.message();
        return "";
    }

    std::string build() {
        next();
        const std::string make = makeProgram();
        if (make.empty()) return "make isn't installed, and building TissDB needs it with a C++17 compiler";
        const fs::path buildDirectory = tissdb::home() / "build";
        const fs::path log = tissdb::home() / "build.log";
        std::error_code error;
        fs::create_directories(buildDirectory, error);
        glia::util::Invocation compile;
        compile.program = make;
        compile.arguments = {"-C", (checkout / "tissdb").string(), "BUILD_DIR=" + buildDirectory.generic_string(), "all"};
        compile.output = log;
        const auto built = glia::util::run(compile);
        {
            std::ofstream errors(log, std::ios::app);
            errors << built.errors;
        }
        const fs::path made = buildDirectory / kServerName;
        if (built.exitCode != 0 || !fs::is_regular_file(made, error)) {
            const auto result = "TissDB didn't build. The whole output is in " + log.string() + ". Its end:" + lastLines(built.errors, 8);
            return result;
        }
        const fs::path bin = tissdb::home() / "bin";
        fs::create_directories(bin, error);
        fs::copy_file(made, bin / kServerName, fs::copy_options::overwrite_existing, error);
        if (error) return "Unable to copy the server to " + bin.string() + ": " + error.message();
        settings.binary = bin / kServerName;
        return "";
    }

    std::string start() {
        next();
        bool started = false;
        return tissdb::startServer(settings, started);
    }

    std::string import(tissdb::Counts& counts) {
        next();
        const tissdb::Client client(settings.port);
        std::string problem = tissdb::importDirectory(client, repository / "data", counts);
        int own = 0;
        if (problem.empty()) problem = importOwnFiles(client, normal(glia::util::gliaHome()), repository, own);
        if (problem.empty()) problem = tissdb::countFiles(client, counts);
        return problem;
    }

    std::string backup(fs::path& file) {
        next();
        file = tissdb::newBackupFile();
        tissdb::Counts counts;
        return tissdb::writeSqlBackup(tissdb::Client(settings.port), file, counts);
    }
};

Outcome fail(Conversation& talk, const std::string& title, const std::string& problem) {
    talk.tell(title, problem);
    Outcome outcome;
    outcome.problem = problem;
    return outcome;
}

Outcome install(Conversation& talk, const fs::path& repository) {
    Installer installer{talk, tissdb::Settings(), repository, fs::path(), 0};
    std::string overview = "The TissDB plugin keeps this repository's data directory in a TissDB database:\n  " +
                           (repository / "data").string() + "\n\nFirst you choose where TissDB comes from and its port. Then:\n";
    for (size_t i = 0; i < installSteps().size(); ++i) overview += "  " + std::to_string(i + 1) + ". " + installSteps()[i] + "\n";
    overview += "\nThe files in the data directory stay where they are. While the plugin is on, glia reads them from the database. "
                "Turning the plugin off writes the database back into them, and keeps a SQL backup.";
    if (talk.choose("Install TissDB", overview, {{"y", "Continue", "Choose the source and the port."}, {"c", "Cancel", "Go back. Nothing is installed."}}) != "y") {
        const auto result = Outcome();
        return result;
    }
    if (!installer.chooseSource() || !installer.choosePort()) return Outcome();
    const std::string source = installer.settings.source == "local" ? "the checkout at " + installer.checkout.string()
                                                                     : std::string(tissdb::kRepositoryUrl) + ", cloned into " + installer.checkout.string();
    if (talk.choose("Install TissDB", "TissDB is built from " + source + ", and listens on port " + std::to_string(installer.settings.port) + ".",
                    {{"y", "Install", "Do the steps listed before."}, {"c", "Cancel", "Go back. Nothing is installed."}}) != "y") {
        const auto result = Outcome();
        return result;
    }
    std::string problem = installer.getSource();
    if (problem.empty()) problem = installer.build();
    if (problem.empty()) problem = installer.start();
    tissdb::Counts counts;
    if (problem.empty()) problem = installer.import(counts);
    fs::path backup;
    if (problem.empty()) problem = installer.backup(backup);
    if (!problem.empty()) {
        tissdb::stopServer(installer.settings);
        return fail(talk, "TissDB: Step " + std::to_string(installer.stepNumber) + " failed", problem + "\n\nThe plugin stays off, and the data directory is as it was.");
    }
    installer.next();
    installer.settings.on = true;
    installer.settings.installed = true;
    installer.settings.repository = repository;
    installer.settings.installedAt = tissdb::utcNow();
    installer.settings.lastBackup = backup.string();
    problem = tissdb::saveSettings(installer.settings);
    if (!problem.empty()) {
        tissdb::stopServer(installer.settings);
        return fail(talk, "TissDB: Step " + std::to_string(installer.stepNumber) + " failed", problem);
    }
    talk.tell("TissDB Installed",
              "The TissDB plugin is on.\n"
              "  Built from: " + installer.checkout.string() + "\n"
              "  Server: " + installer.settings.binary.string() + ", port " + std::to_string(installer.settings.port) + "\n"
              "  Database: " + std::string(tissdb::kDatabase) + ", " + plural(counts.files, "file", "files") + " as " +
              plural(counts.records, "record", "records") + " in " + plural(counts.collections, "table", "tables") + "\n"
              "  Backup: " + backup.string() + "\n"
              "  Server log: " + tissdb::logFile().string() + "\n\n"
              "glia now reads " + (repository / "data").string() + " from TissDB. Turn the plugin off in File > Plugins to write it back.");
    Outcome outcome;
    outcome.changed = true;
    return outcome;
}

Outcome restore(Conversation& talk, tissdb::Settings settings) {
    const auto list = tissdb::backups();
    std::vector<Choice> choices;
    std::string text = "The backups, the newest first:\n";
    for (size_t i = 0; i < list.size() && i < 5; ++i) {
        const std::string key = std::to_string(i + 1);
        choices.push_back({key, "Backup " + key, "Restore " + list[i].filename().string() + "."});
        text += "  " + key + ". " + describeBackup(list[i]) + "\n";
    }
    choices.push_back({"c", "Cancel", "Go back. Nothing is changed."});
    const std::string picked = talk.choose("TissDB: Restore", text, choices);
    if (picked.empty() || picked == "c") return Outcome();
    const fs::path file = list[static_cast<size_t>(std::atoi(picked.c_str()) - 1)];
    const std::vector<std::string> steps = {"Start the TissDB server on port " + std::to_string(settings.port),
                                            "Restore the database from " + file.filename().string(),
                                            "Turn the plugin on: glia reads its data from TissDB"};
    talk.step(1, 3, steps[0]);
    bool started = false;
    std::string problem = tissdb::startServer(settings, started);
    tissdb::Counts counts;
    if (problem.empty()) {
        talk.step(2, 3, steps[1]);
        problem = tissdb::restoreSqlBackup(tissdb::Client(settings.port), file, counts);
    }
    if (problem.empty()) {
        talk.step(3, 3, steps[2]);
        settings.on = true;
        problem = tissdb::saveSettings(settings);
    }
    if (!problem.empty()) {
        if (started) tissdb::stopServer(settings);
        return fail(talk, "TissDB: Restore failed", problem + "\n\nThe plugin stays off.");
    }
    talk.tell("TissDB Restored", "The TissDB plugin is on, with " + plural(counts.files, "file", "files") + " as " + plural(counts.records, "record", "records") + " from " + file.string() +
                                     ".\nglia reads " + (settings.repository / "data").string() + " from TissDB on port " + std::to_string(settings.port) + ".");
    Outcome outcome;
    outcome.changed = true;
    return outcome;
}
}

bool isOn() {
    tissdb::Settings settings;
    const bool on = tissdb::loadSettings(settings).empty() && settings.on;
    return on;
}

std::string describe() {
    tissdb::Settings settings;
    const std::string problem = tissdb::loadSettings(settings);
    if (!problem.empty()) return "Settings can't be read: " + problem;
    if (settings.on) return "On: " + (settings.repository / "data").string() + " is in TissDB on port " + std::to_string(settings.port);
    if (settings.installed) return "Off. Installed before, with " + plural(static_cast<int>(tissdb::backups().size()), "backup", "backups");
    return "Off. Not installed";
}

Outcome turnOn(Conversation& talk, const fs::path& repository) {
    tissdb::Settings settings;
    std::string problem = tissdb::loadSettings(settings);
    if (!problem.empty()) return fail(talk, "TissDB", problem);
    if (settings.on) {
        talk.tell("TissDB", "The TissDB plugin is on already.");
        return Outcome();
    }
    const fs::path data = normal(repository) / "data";
    std::error_code error;
    if (!fs::is_directory(data, error)) return fail(talk, "TissDB", "There is no data directory to keep in TissDB: " + data.string());
    if (!settings.installed || tissdb::backups().empty()) return install(talk, normal(repository));

    std::string text = "The TissDB plugin was installed before";
    if (!settings.installedAt.empty()) text += ", on " + settings.installedAt;
    text += ", for " + (settings.repository / "data").string() + ".\nThe newest backup is " + describeBackup(tissdb::backups().front()) +
            ".\n\nRestore: start the installed server and restore a backup into it.\nNew installation: install TissDB again, and copy " +
            data.string() + " into it as it is now. The backups are kept.";
    const std::string how = talk.choose("TissDB: Turn On", text,
                                        {{"r", "Restore Backup", "Restore the database from a backup."},
                                         {"n", "New Installation", "Install TissDB again and copy the data directory into it."},
                                         {"c", "Cancel", "Go back. Nothing is changed."}});
    if (how == "r") return restore(talk, settings);
    if (how == "n") return install(talk, normal(repository));
    return Outcome();
}

Outcome turnOff(Conversation& talk) {
    tissdb::Settings settings;
    std::string problem = tissdb::loadSettings(settings);
    if (!problem.empty()) return fail(talk, "TissDB", problem);
    if (!settings.on) {
        talk.tell("TissDB", "The TissDB plugin is off already.");
        return Outcome();
    }
    const fs::path data = settings.repository / "data";
    const std::vector<std::string> steps = {"Make sure the TissDB server is running",
                                            "Write a SQL backup of the database into " + tissdb::backupDirectory().string(),
                                            "Export the database into " + data.string() + ", and glia's own files into " +
                                                normal(glia::util::gliaHome()).string(),
                                            "Stop the TissDB server",
                                            "Turn the plugin off: glia reads the data directory's files again"};
    std::string text = "Turning the TissDB plugin off:\n";
    for (size_t i = 0; i < steps.size(); ++i) text += "  " + std::to_string(i + 1) + ". " + steps[i] + "\n";
    text += "\nEach file that the database holds is made again from its records and replaces the one in the data directory. "
            "What the records don't hold, such as comments and spacing, isn't kept. Files that the database hasn't got are left.";
    if (talk.choose("TissDB: Turn Off", text, {{"y", "Turn Off", "Export the database and turn the plugin off."}, {"c", "Cancel", "Go back. Nothing is changed."}}) != "y") {
        const auto result = Outcome();
        return result;
    }
    const int total = static_cast<int>(steps.size());
    talk.step(1, total, steps[0]);
    std::string notice;
    problem = tissdb::ensureServing(settings, notice);
    if (!notice.empty()) talk.tell("TissDB", notice);
    const tissdb::Client client(settings.port);
    tissdb::Counts backedUp, exported;
    const fs::path backup = tissdb::newBackupFile();
    if (problem.empty()) {
        talk.step(2, total, steps[1]);
        problem = tissdb::writeSqlBackup(client, backup, backedUp);
    }
    if (problem.empty()) {
        talk.step(3, total, steps[2]);
        problem = tissdb::exportDirectory(client, data, exported);
    }
    int ownExported = 0;
    if (problem.empty()) problem = exportOwnFiles(client, normal(glia::util::gliaHome()), normal(settings.repository), ownExported);
    if (problem.empty()) {
        talk.step(4, total, steps[3]);
        problem = tissdb::stopServer(settings);
    }
    if (problem.empty()) {
        talk.step(5, total, steps[4]);
        settings.on = false;
        settings.lastBackup = backup.string();
        problem = tissdb::saveSettings(settings);
    }
    if (!problem.empty()) return fail(talk, "TissDB: Turning off failed", problem + "\n\nThe plugin stays on.");
    talk.tell("TissDB Off", "The TissDB plugin is off.\n"
                            "  Exported: " + plural(exported.files, "file", "files") + ", made from " + plural(exported.records, "record", "records") + ", into " + data.string() + "\n"
                            "  glia's own files: " + plural(ownExported, "file", "files") + " written back\n"
                            "  SQL backup: " + backup.string() + "\n\n"
                            "Turning it on again offers to restore this backup, or to install it afresh.");
    Outcome outcome;
    outcome.changed = true;
    return outcome;
}

}
