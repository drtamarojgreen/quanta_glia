#ifndef GLIA_APP_TUI_CONTAINER_H
#define GLIA_APP_TUI_CONTAINER_H

#include "../../util/shell_utils.h"
#include "tui_widgets.h"
#include <filesystem>
#include <functional>
#include <ostream>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace glia::app {

// The directory git would clone the URL into, or "" if it isn't a plain directory name.
std::string repositoryDirectory(const std::string& url);

// A value as it is written in a configuration file, and read from one.
std::string yamlString(const std::string& value);
// Returns false if a quote isn't closed.
bool yamlUnquote(const std::string& text, std::string& value);

// Edits a repository inside a running Docker container, from the host. The fields and
// buttons are drawn in the left panel, and the progress of each action in the right one.
class ContainerWorkspace {
public:
    using LineHandler = std::function<void(const std::string&)>;
    using Runner = std::function<glia::util::ExecResult(const std::string& command, const LineHandler& onLine)>;

    struct Fields {
        std::string containerId;
        std::string repositoryUrl;
        std::string commitHash;
        std::string copyPath;
    };

    struct FieldInfo {
        std::string key;        // on the page
        std::string label;
        std::string help;
        std::string configKey;  // in the configuration file
        std::string next;       // what Enter moves on to
        std::string Fields::*value;
    };
    static const std::vector<FieldInfo>& fieldInfo();

    struct ButtonInfo {
        std::string key;
        std::string label;
        std::string help;
    };
    static const std::vector<ButtonInfo>& buttonInfo();

    // The file in the host directory that holds the saved fields.
    static const std::string kConfigName;
    enum class Config { None, Loaded, Unusable };
    // The progress explains why a file can't be used.
    Config loadConfig();
    bool saveConfig();
    // Whether the field still has the value from the configuration file.
    bool isSaved(const FieldInfo& field) const;
    // Puts back the value from the configuration file, if it has one.
    void revert(const FieldInfo& field);
    // For the File menu: takes the fields as saved, or empties them and forgets what was saved.
    void adopt(const Fields& values);
    void forget();
    bool hasUnsavedFields() const;

    struct Editing {
        std::string key;
        std::string text;
        size_t cursor;
    };

    // Files are copied to hostDir, which must be absolute.
    explicit ContainerWorkspace(std::filesystem::path hostDir, Runner runner = glia::util::execStreaming);

    Fields fields;
    void onProgress(std::function<void()> redraw) { m_redraw = std::move(redraw); }
    // Asked before anything is overwritten on the host or removed from the container.
    void onConfirm(std::function<bool(const std::string&)> confirm) { m_confirm = std::move(confirm); }

    // Each action stops at its first failed step and returns whether every step succeeded.
    bool setup();
    bool archive();
    bool makePatch();
    bool copyPatch();
    bool clean();
    bool copy();

    // Reads a text file in the container. Returns what went wrong, or "".
    std::string readFile(const std::string& path, std::string& content) const;
    // Lists a folder in the container, relative to home, for the file browser. found says
    // whether each is a folder. Returns what went wrong, or "".
    std::string listFolder(const std::string& folder, size_t most, std::string& home, std::string& here,
                           std::vector<std::pair<bool, std::string>>& found) const;

    struct Change {
        char status;  // A, M, D or T, as git shows it
        std::string path;
        bool selected = true;
    };
    struct Push {
        std::string remote;
        std::vector<std::string> notes;  // what to know before agreeing
        std::vector<Change> changes;
        std::string message;

        size_t selected() const;
        // Takes a change's number, counted from 1. Returns false if there is none.
        bool toggle(const std::string& number);
        void toggleAll();
    };
    // Pushing takes two steps, with the changes to agree to in between. The work is done on
    // the host, with its SSH keys, in a temporary repository that endPush removes.
    bool preparePush();
    Push push;
    bool finishPush();
    void endPush();

    // editing is the field whose text is being typed, if any.
    // The progress takes no more than visibleRows, if given, so that its end can be seen.
    void render(std::ostream& out, int width, int visibleRows, const Style& style, const Editing* editing = nullptr) const;

private:
    enum class Status { Heading, Info, Output, Running, Ok, Failed };
    struct Entry {
        Status status;
        std::string text;
    };

    bool begin(const std::string& action, bool needsRepository);
    bool fail(const std::string& reason);
    void info(const std::string& text);
    glia::util::ExecResult step(const std::string& label, const std::vector<std::string>& dockerArgs);
    glia::util::ExecResult run(const std::string& label, const std::vector<std::string>& program);
    std::vector<std::string> git(const std::filesystem::path& directory, const std::vector<std::string>& args) const;
    bool listChanges(const std::string& base);
    bool findHome();
    bool archiveToHost(const std::string& suffix);
    bool copyFile(const std::string& containerPath, const std::filesystem::path& hostPath);
    bool confirmOverwrite(const std::vector<std::filesystem::path>& hostPaths);
    void redraw() const;

    std::filesystem::path m_hostDir;
    Runner m_runner;
    std::function<void()> m_redraw;
    std::function<bool(const std::string&)> m_confirm;
    Fields m_saved;  // as in the configuration file
    Config m_config = Config::None;
    std::string m_home;       // home directory in the container
    std::string m_directory;  // repository directory, relative to m_home
    std::set<std::pair<std::string, std::string>> m_cloned;  // container and directory, for Clean
    std::filesystem::path m_pushDirectory;   // temporary
    std::filesystem::path m_pushRepository;  // in it
    std::string m_pushBase;
    std::vector<Entry> m_log;
    std::string m_liveOutput;  // latest output line of the running step
};

}

#endif
