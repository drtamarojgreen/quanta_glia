#ifndef GLIA_UTIL_TISSDB_SERVICE_H
#define GLIA_UTIL_TISSDB_SERVICE_H

#include <filesystem>
#include <string>
#include <vector>

// The TissDB plugin's settings and server. Everything is in $GLIA_HOME/tissdb:
//
//   tissdb.conf   the settings, one key=value a line
//   bin/          the server that was built
//   src/          the quanta_tissu repository, when it was cloned
//   data/         the server's own files
//   backups/      SQL scripts of the database, one for each time it was exported
//   tissdb.log    what the server prints
//   tissdb.pid    the server that glia started
//
// Each function returns what went wrong, or "".
namespace glia::util::tissdb {

constexpr int kDefaultPort = 9876;
extern const char* const kRepositoryUrl;  // quanta_tissu on GitHub

struct Settings {
    bool on = false;         // glia's data is in the database
    bool installed = false;  // a server was built
    int port = kDefaultPort;
    std::string source;      // where it was built from: "local" or "repository"
    std::filesystem::path sourcePath;  // the quanta_tissu checkout
    std::filesystem::path binary;      // the server
    std::filesystem::path repository;  // whose data directory the database holds
    std::string installedAt;          // when, in UTC
    std::string lastBackup;            // the newest backup's file
};

std::filesystem::path home();
std::filesystem::path settingsFile();
std::filesystem::path backupDirectory();
std::filesystem::path serverDataDirectory();
std::filesystem::path logFile();
std::filesystem::path pidFile();

// Without a settings file, the settings are the defaults, and nothing is wrong.
std::string loadSettings(Settings& settings);
std::string saveSettings(const Settings& settings);

// The SQL backups, the newest first.
std::vector<std::filesystem::path> backups();
// The file for the next backup, named for the time.
std::filesystem::path newBackupFile();

// Whether a port can be one for the server.
bool validPort(int port);

// Starts the server in the background, unless a TissDB server already answers on the port, and
// waits until it answers. started says whether it was started, as a server that starts has an
// empty database.
std::string startServer(const Settings& settings, bool& started);
// A plugin that is on has its server answering, with the data in it. A server that had to be
// started has an empty database, as TissDB keeps no documents over a restart, so then the newest
// backup is restored. notice says what was done, when anything was.
std::string ensureServing(const Settings& settings, std::string& notice);
// Stops the server that glia started. Nothing is wrong if none is running.
std::string stopServer(const Settings& settings);

}

#endif
