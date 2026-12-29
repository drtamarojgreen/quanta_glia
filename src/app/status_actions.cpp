// What the File and Macro menus do in a terminal.
#include "status_cmd.h"
#include "tissdb_plugin.h"
#include "tui/tui_browser.h"
#include "tui/tui_configuration.h"
#include "../core/state.h"
#include "../util/data_files.h"
#include "../util/fs_utils.h"
#include "../util/i18n.h"
#include "../util/string_utils.h"
#include "../util/user_files.h"
#include <algorithm>
#include <iostream>
#include <sstream>
#include <system_error>

namespace glia::app {

namespace fs = std::filesystem;
using glia::util::printable;
using glia::util::startsWith;
using glia::util::trim;
using glia::util::i18n::mark;
using glia::util::i18n::tr;
using glia::util::i18n::trCount;
using glia::util::i18n::trText;

namespace {
// The menus' keys, which no panel has in the menus.
const std::string kBrowse = "B";
const std::string kSelectPlugins = "U";
const std::string kLoadConfiguration = "O";
const std::string kSaveConfiguration = "W";
const std::string kSaveConfigurationAs = "F";
const std::string kClearConfiguration = "X";
const std::string kLoadMacro = "G";
const std::string kRecordMacro = "m";
const std::string kPlayMacro = "M";
const std::string kSaveMacro = "K";

const std::string kMenuPrefix = "nav:";
const std::string kPluginPrefix = "plugin:";
const std::string kTissdbRow = "plugin:tissdb";

// A kind of file that the menus save and load.
struct FileKind {
    const char* directory;  // in ~/.glia
    const char* extension;
    size_t limit;
    bool (*owns)(const fs::path&, const std::string&);
    const char* loadTitle;
    const char* saveTitle;
    const char* foreign;
};

bool ownsMacro(const fs::path&, const std::string& content) {
    const bool owned = Macro::recognizes(content);
    return owned;
}

const FileKind& configurationKind() {
    static const FileKind kind = {"configurations", ".yaml", configuration::kLargestFile, configuration::owns,
                                  mark("Load Configuration"), mark("Save Configuration"),
                                  mark("That file isn't a Glia configuration, so it won't be replaced. Choose another name.")};
    return kind;
}

const FileKind& macroKind() {
    static const FileKind kind = {"macros", ".macro", Macro::kLargestFile, ownsMacro,
                                  mark("Load Macro"), mark("Save Macro"),
                                  mark("That file isn't a Glia macro, so it won't be replaced. Choose another name.")};
    return kind;
}

fs::path directoryOf(const FileKind& kind) {
    const fs::path home(glia::util::gliaHome());
    return home / kind.directory;
}

void say(Screen& screen, const std::string& title, const std::string& text) {
    std::string body;
    for (const auto& row : wrapWords(text, screen.popupColumns())) body += (body.empty() ? "" : "\n") + row;
    screen.choose(title, body, {{"n", tr("Close"), tr("Go back."), true}});
}

bool agree(Screen& screen, const std::string& title, const std::string& text, const std::string& yes) {
    const std::string answer = screen.choose(title, text, {{"n", tr("Cancel"), tr("Go back. Nothing is changed."), false},
                                                           {"y", yes, tr("Go ahead."), true}});
    return answer == "y";
}

// Lines wrapped to the width, keeping the blank ones.
std::string paragraphs(const std::string& text, int width) {
    std::string wrapped;
    std::istringstream lines(text);
    bool first = true;
    for (std::string line; std::getline(lines, line); first = false) {
        if (!first) wrapped += "\n";
        const auto rows = wrapWords(printable(line), width);
        for (size_t i = 0; i < rows.size(); ++i) wrapped += (i ? "\n" : "") + rows[i];
    }
    return wrapped;
}

// The TissDB plugin's questions as dialogs, and its steps on the help line and in the
// notifications. Without a terminal, as plain lines.
class DialogConversation : public tissdb_plugin::Conversation {
public:
    DialogConversation(Screen& screen, NotificationCenter& notifications, std::function<Frame()> page)
        : m_screen(screen), m_notifications(notifications), m_page(std::move(page)) {}

    std::string choose(const std::string& title, const std::string& text, const std::vector<tissdb_plugin::Choice>& choices) override {
        std::vector<PopupButton> buttons;
        for (const auto& choice : choices) buttons.push_back({choice.key, choice.label, choice.help, false});
        // The first button is what Esc picks, so it is the one that goes back.
        std::stable_partition(buttons.begin(), buttons.end(), [](const PopupButton& button) {
            const bool back = button.key == "c";
            return back;
        });
        if (buttons.size() > 1) buttons.back().main = true;
        if (m_screen.interactive) return m_screen.choose(title, paragraphs(text, m_screen.popupColumns()), buttons);
        std::cout << title << "\n" << text << "\n";
        std::string keys;
        for (const auto& button : buttons) {
            std::cout << "  " << button.key << ": " << button.label << "\n";
            keys += (keys.empty() ? "" : "/") + button.key;
        }
        std::string next;
        const auto typed = m_screen.askField(tr("Choice") + " (" + keys + ")", "", next);
        if (!typed) return "";
        for (const auto& button : buttons) {
            if (button.key == trim(*typed)) return button.key;
        }
        return "";
    }

    std::optional<std::string> ask(const std::string& title, const std::string& help, const std::string&) override {
        std::string next;
        const auto typed = m_screen.askField(title, help, next, false, true);
        if (!next.empty()) return std::nullopt;
        return typed;
    }

    void step(int number, int total, const std::string& text) override {
        const std::string line = tr("Step {0} of {1}: {2}", {std::to_string(number), std::to_string(total), text});
        m_notifications.add("TissDB: " + line, "INFO");
        if (!m_screen.interactive) {
            std::cout << line << "\n";
            return;
        }
        Frame busy = m_page();
        busy.help = line;
        m_screen.show(busy);
    }

    void tell(const std::string& title, const std::string& text) override {
        if (!m_screen.interactive) {
            std::cout << title << "\n" << text << "\n";
            return;
        }
        m_screen.choose(title, paragraphs(text, m_screen.popupColumns()), {{"n", tr("Close"), tr("Go back."), true}});
    }

private:
    Screen& m_screen;
    NotificationCenter& m_notifications;
    std::function<Frame()> m_page;
};

// As the browser writes a folder, so that the two can be compared.
std::string folderPath(const fs::path& path) {
    browser::HostFiles files;
    std::error_code error;
    const std::string here = fs::current_path(error).string();
    return files.resolve(here, path.string());
}

std::vector<browser::Place> hostPlaces(const std::string& start) {
    std::vector<browser::Place> places;
    if (!start.empty()) places.push_back({tr("Start folder"), start, false});
    const std::string home = glia::util::expandUser("~");
    if (home != "~") places.push_back({tr("Home"), folderPath(home), false});
    std::error_code error;
    if (fs::is_directory(directoryOf(configurationKind()), error)) {
        places.push_back({tr("Configurations"), folderPath(directoryOf(configurationKind())), false});
    }
    if (fs::is_directory(directoryOf(macroKind()), error)) {
        places.push_back({tr("Macros"), folderPath(directoryOf(macroKind())), false});
    }
    for (const auto& root : browser::HostFiles::roots()) places.push_back({root, root, false});
    return places;
}

browser::Request requestFor(const FileKind& kind, const std::string& start) {
    browser::Request request;
    request.folder = folderPath(directoryOf(kind));
    request.otherwise = start;
    request.creatable = {request.folder};
    request.extensions = {kind.extension};
    if (request.extensions.front() == ".yaml") request.extensions.emplace_back(".yml");
    request.places = hostPlaces(start);
    return request;
}

// The file to save to, starting from the one it was saved to before.
std::optional<fs::path> chooseSavePath(Screen& screen, const FileKind& kind, const std::string& start, const fs::path& previous) {
    browser::HostFiles files;
    browser::Request request = requestFor(kind, start);
    request.title = tr(kind.saveTitle);
    request.action = tr("Save");
    request.mode = browser::Mode::Save;
    if (!previous.empty()) {
        const fs::path full(folderPath(previous));
        request.folder = full.parent_path().string();
        request.name = full.filename().string();
    }
    const auto path = browser::browse(screen, files, std::move(request));
    if (!path) return std::nullopt;
    return fs::path(*path);
}

std::optional<fs::path> chooseFileToLoad(Screen& screen, const FileKind& kind, const std::string& start, const fs::path& here) {
    browser::HostFiles files;
    browser::Request request = requestFor(kind, start);
    request.title = tr(kind.loadTitle);
    request.action = tr("Load");
    std::error_code error;
    if (!here.empty() && fs::is_regular_file(here, error)) {
        // Named for what it is, as its folder isn't where configurations are saved.
        request.places.insert(request.places.begin(), {here.filename().string(), folderPath(here), true});
        if (glia::util::savedNames(directoryOf(kind), kind.extension).empty()) {
            request.folder = start;
            request.name = here.filename().string();
        }
    }
    const auto path = browser::browse(screen, files, std::move(request));
    if (!path) return std::nullopt;
    return fs::path(*path);
}

// Writes the file. Another file of the kind is replaced only after asking, and any other
// file never.
bool saveFile(Screen& screen, const FileKind& kind, const fs::path& path, const fs::path& current, const std::string& content) {
    const std::string title = tr(kind.saveTitle);
    std::error_code error;
    if (fs::exists(fs::symlink_status(path, error))) {
        std::string existing;
        if (!glia::util::readUserFile(path, existing, kind.limit).empty() || !kind.owns(path, existing)) {
            say(screen, title, tr(kind.foreign));
            return false;
        }
        const bool other = path.lexically_normal() != current.lexically_normal();
        const std::string question = tr("Replace this file?") + "\n" + printable(path.string());
        if (other && !agree(screen, title, question, tr("Replace"))) return false;
    }
    error.clear();
    if (folderPath(path.parent_path()) == folderPath(directoryOf(kind))) fs::create_directories(path.parent_path(), error);
    const std::string problem = glia::util::writePrivately(path, content);
    if (problem.empty()) return true;
    say(screen, title, trText(printable(problem)));
    return false;
}

std::string shortName(const fs::path& path) {
    const std::string name = path.stem().string();
    return printable(name);
}

std::string placeName(const std::string& place) {
    if (place == Macro::kAnywhere) return tr("Start");
    if (place == Macro::kDocument) return tr("Plan editor");
    if (place == "Glia") return tr("Dashboard panels");
    for (const auto& field : ContainerWorkspace::fieldInfo()) {
        if (place == field.key) return tr(field.label);
    }
    if (place == "<") return tr("Original");
    if (place == ">") return tr("Modified");
    return trText(printable(place));
}

std::string describe(const MacroStep& step) {
    using Kind = MacroStep::Kind;
    const std::string value = printable(step.value);
    std::string what;
    switch (step.kind) {
        case Kind::Input: what = value.empty() ? tr("press Enter") : tr("enter {0}", {value}); break;
        case Kind::Prompt: what = value.empty() ? tr("answer with nothing") : tr("answer {0}", {value}); break;
        case Kind::Field: what = value.empty() ? tr("empty the field") : tr("fill in {0}", {value}); break;
        case Kind::Cancel:
        case Kind::Escape: what = tr("cancel"); break;
        case Kind::Type: what = tr("type {0}", {value}); break;
        case Kind::Key: what = tr("key {0}, times: {1}", {value, std::to_string(step.number)}); break;
        case Kind::Click: what = tr("click {0}", {value}); break;
    }
    return placeName(step.place) + ": " + what;
}
}

void StatusCommand::addFileMenu(Frame& frame) const {
    const std::string group = tr("File");
    const auto add = [&](const std::string& key, const std::string& label, const std::string& help) {
        frame.nav.push_back({kMenuPrefix + key, key, label, help, false, group, "File", false});
    };
    add(kBrowse, tr("Browse..."), tr("Browse files. Configurations and macros load, and others open in Diff."));
    add(kLoadConfiguration, tr("Load..."), tr("Load a configuration: the Container fields, the settings and the plugins."));
    add(kSaveConfiguration, tr("Save"), m_configurationFile.empty()
                                            ? tr("Save the configuration. The first time asks for a name.")
                                            : tr("Save the configuration to {0}.", {shortName(m_configurationFile)}));
    add(kSaveConfigurationAs, tr("Save As..."), tr("Save the configuration under another name."));
    add(kSelectPlugins, tr("Plugins..."), tr("Select which plugins are on."));
    add(kClearConfiguration, tr("Clear..."), tr("Empty the Container fields and restore the default settings. Asks first."));
    // The same as Session > Quit, where a File menu usually has it too.
    add("Q", tr("Quit"), tr("Leave glia. Asks first."));
}

void StatusCommand::addMacroMenu(Frame& frame) const {
    const std::string group = tr("Macro");
    const bool none = m_menuMacro.empty();
    const auto add = [&](const std::string& key, const std::string& label, const std::string& help, bool disabled) {
        frame.nav.push_back({kMenuPrefix + key, key, label, help, false, group, "Macro", disabled});
    };
    const std::string nothing = tr("There is no macro yet. Record or load one first.");
    add(kLoadMacro, tr("Load..."), tr("Load a saved macro. Its steps are shown before it first plays."), false);
    if (m_menuMacro.recording()) add(kRecordMacro, tr("Stop Recording"), tr("End the recording. Save keeps it."), false);
    else add(kRecordMacro, tr("Record"), tr("Record what is done from here. Confirmations and PINs aren't recorded."), false);
    add(kPlayMacro, tr("Play"), none ? nothing : tr("Play the macro from where it started. Esc stops it."), none);
    add(kSaveMacro, tr("Save..."), none ? nothing : tr("Save the macro under a name."), none);
}

void StatusCommand::connectMenus() {
    Screen::Hooks hooks;
    hooks.act = [this](std::string& input, const std::string& place) {
        m_fileToShow.clear();  // what is entered now is for something else
        const bool handled = menuAction(input, place, m_screen->openKey());
        return handled;
    };
    hooks.browse = [this](const std::string& id, const std::string& text) {
        auto picked = browseFor(id, text);
        return picked;
    };
    hooks.allow = [this](const MacroStep& step) {
        const bool allowed = allowStep(step);
        return allowed;
    };
    hooks.played = [this](const std::string& message, bool finished) {
        m_notifications->add(message, finished ? "SUCCESS" : "WARNING");
    };
    m_screen->connect(&m_menuMacro, std::move(hooks));
}

bool StatusCommand::menuAction(std::string& input, const std::string& place, const std::string& startKey) {
    if (!m_screen->interactive || m_menuMacro.playing()) return false;
    std::string key;
    if (startsWith(input, kMenuPrefix)) key = input.substr(kMenuPrefix.size());
    else if (place == "Glia" && (input == kRecordMacro || input == kPlayMacro) && m_keyMapper->getAction(input).empty()) {
        key = input;  // as typed keys too, unless config.yaml gives them another meaning
    }
    else return false;

    if (key == kBrowse) {
        if (browseAnyFile()) return true;
        input = kMenuPrefix + "9";  // Diff, where the page is left for
        return false;
    }
    if (key == kSelectPlugins) selectPlugins();
    else if (key == kLoadConfiguration) loadConfiguration();
    else if (key == kSaveConfiguration) saveConfiguration(false);
    else if (key == kSaveConfigurationAs) saveConfiguration(true);
    else if (key == kClearConfiguration) clearConfiguration();
    else if (key == kLoadMacro) loadMacro();
    else if (key == kSaveMacro) saveMacro();
    else if (key == kPlayMacro) playMacro();
    else if (key == kRecordMacro) {
        // The Palette and the other pages that close are left first, and start from the panel under them.
        const bool lasts = place == "Glia" || place == "Container" || place == "Plan" || place == "Taskbox" ||
                           place == "Workflows" || place == "Sips" || place == "VisionLint" || place == "(Vim)";
        if (!m_menuMacro.recording() && !lasts) return false;
        recordMacro(place, startKey);
    } else return false;
    return true;
}

void StatusCommand::loadConfiguration() {
    const fs::path here = fs::path(m_startDirectory) / ContainerWorkspace::kConfigName;
    const auto path = chooseFileToLoad(*m_screen, configurationKind(), m_startDirectory, here);
    if (path) openConfiguration(*path);
}

// Nothing changes unless all of it can.
bool StatusCommand::openConfiguration(const fs::path& file) {
    const FileKind& kind = configurationKind();
    const fs::path* path = &file;
    const std::string title = tr(kind.loadTitle);
    std::string content;
    configuration::Values values;
    configuration::Selection selected;
    std::string problem = glia::util::readUserFile(*path, content, kind.limit);
    if (problem.empty()) {
        std::vector<std::string> themes;
        for (const auto& theme : m_themes->themes) themes.push_back(theme.name);
        problem = configuration::read(content, themes, values, selected);
    }
    if (!problem.empty()) {
        say(*m_screen, title, trText(problem) + ": " + printable(path->string()));
        return false;
    }
    if (m_container->hasUnsavedFields()) {
        const std::string question = tr("The container fields have changes that aren't saved.") + "\n" + tr("Replace them?");
        const bool replace = agree(*m_screen, title, question, tr("Load"));
        if (!replace) return false;
    }
    size_t absent = 0;
    auto off = m_pluginsOff;
    for (const auto& choice : selected) {
        const std::string& name = choice.first;  // not a binding, which C++17 can't capture
        const bool on = choice.second;
        const bool there = std::any_of(m_plugins.begin(), m_plugins.end(), [&](const plugins::Plugin& plugin) {
            const bool same = plugin.name == name;
            return same;
        });
        if (!there) ++absent;
        else if (on) off.erase(name);
        else off.insert(name);
    }
    if (off != m_pluginsOff && !setPluginsOff(off, title)) return false;

    using glia::core::State;
    auto fields = m_container->fields;
    for (const auto& field : ContainerWorkspace::fieldInfo()) {
        if (values.count(field.configKey)) fields.*field.value = values[field.configKey];
    }
    m_container->adopt(fields);
    if (values.count(configuration::kTheme)) setThemeQuietly(values[configuration::kTheme]);
    if (values.count(configuration::kTimeFormat)) {
        m_context.absoluteTime = values[configuration::kTimeFormat] == "absolute";
        State::set("tui_time_format", values[configuration::kTimeFormat]);
    }
    if (values.count(configuration::kTimeZone)) {
        m_context.useUtc = values[configuration::kTimeZone] == "utc";
        State::set("tui_timezone", values[configuration::kTimeZone]);
    }
    if (values.count(configuration::kDense)) {
        m_context.denseMode = values[configuration::kDense] == "on";
        State::set("tui_dense_mode", m_context.denseMode ? "1" : "0");
    }
    m_configurationFile = *path;
    m_notifications->add("Configuration loaded: " + shortName(*path), "SUCCESS");
    if (absent > 0) m_notifications->add("Plugins in the configuration that aren't installed: " + std::to_string(absent), "WARNING");
    return true;
}

void StatusCommand::saveConfiguration(bool asNew) {
    const FileKind& kind = configurationKind();
    configuration::Values values;
    for (const auto& field : ContainerWorkspace::fieldInfo()) values[field.configKey] = m_container->fields.*field.value;
    values[configuration::kTheme] = m_themes->currentName();
    values[configuration::kTimeFormat] = m_context.absoluteTime ? "absolute" : "relative";
    values[configuration::kTimeZone] = m_context.useUtc ? "utc" : "local";
    values[configuration::kDense] = m_context.denseMode ? "on" : "off";
    configuration::Selection selected;
    for (const auto& plugin : m_plugins) selected[plugin.name] = m_pluginsOff.count(plugin.name) == 0;
    const std::string content = configuration::write(values, selected);

    fs::path path = m_configurationFile;
    bool choose = asNew || path.empty();
    while (true) {
        if (choose) {
            const auto picked = chooseSavePath(*m_screen, kind, m_startDirectory, path);
            if (!picked) return;
            path = *picked;
        }
        if (saveFile(*m_screen, kind, path, m_configurationFile, content)) break;
        if (!choose || !std::cin) return;  // otherwise another name can be chosen
    }
    m_configurationFile = path;
    m_container->adopt(m_container->fields);
    m_notifications->add("Configuration saved: " + shortName(path), "SUCCESS");
}

void StatusCommand::clearConfiguration() {
    std::string text = tr("Empty the Container fields and restore the default settings?") + "\n" +
                       tr("Saved files are not changed.");
    auto off = m_pluginsOff;
    std::string turnedOn;
    for (const auto& plugin : m_plugins) {
        if (off.erase(plugin.name) == 0) continue;
        turnedOn += "\n  " + printable(plugin.name);
        for (const auto& command : plugin.commands) turnedOn += "\n    " + printable(command.name + ": " + command.target);
    }
    if (!turnedOn.empty()) text += "\n" + tr("These plugins are turned on, with the commands they run:") + turnedOn;
    if (!agree(*m_screen, tr("Clear Configuration"), text, tr("Clear"))) return;
    if (off != m_pluginsOff && !setPluginsOff(off, "")) return;
    using glia::core::State;
    m_container->forget();
    setThemeQuietly(m_themes->themes.front().name);
    m_context.absoluteTime = true;
    m_context.useUtc = false;
    m_context.denseMode = false;
    State::set("tui_time_format", "absolute");
    State::set("tui_timezone", "local");
    State::set("tui_dense_mode", "0");
    m_configurationFile.clear();
    m_notifications->add("Configuration cleared", "SUCCESS");
}

bool StatusCommand::mayReplaceMacro() {
    if (!m_menuMacro.unsaved()) return true;
    const bool replace = agree(*m_screen, tr("Macro"), tr("The macro hasn't been saved.") + "\n" + tr("Replace it?"), tr("Replace"));
    return replace;
}

void StatusCommand::loadMacro() {
    const auto path = chooseFileToLoad(*m_screen, macroKind(), m_startDirectory, {});
    if (path) openMacro(*path);
}

bool StatusCommand::openMacro(const fs::path& file) {
    if (!mayReplaceMacro()) return false;
    const FileKind& kind = macroKind();
    const fs::path* path = &file;
    std::string content;
    std::string problem = glia::util::readUserFile(*path, content, kind.limit);
    Macro loaded;
    if (problem.empty()) problem = loaded.read(content, macroPanelKeys());
    if (!problem.empty()) {
        say(*m_screen, tr(kind.loadTitle), trText(problem) + ": " + printable(path->string()));
        return false;
    }
    m_menuMacro = std::move(loaded);
    m_macroFile = *path;
    m_notifications->add("Macro loaded: " + shortName(*path), "SUCCESS");
    return true;
}

void StatusCommand::recordMacro(const std::string& place, const std::string& startKey) {
    if (m_menuMacro.recording()) {
        m_menuMacro.stop();
        m_notifications->add("Macro stopped (" + std::to_string(m_menuMacro.recordedSteps()) + " steps)", "INFO");
        return;
    }
    if (!mayReplaceMacro()) return;
    std::vector<MacroStep> lead;
    if (!startKey.empty()) lead.push_back({MacroStep::Kind::Input, Macro::kAnywhere, kMenuPrefix + startKey, -1});
    if (place == "(Vim)") lead.push_back({MacroStep::Kind::Input, "Glia", "V", -1});
    m_menuMacro.record(std::move(lead));
    m_macroFile.clear();
    m_notifications->add("Macro recording started", "INFO");
}

void StatusCommand::playMacro() {
    if (m_menuMacro.recording()) m_menuMacro.stop();
    if (m_menuMacro.empty()) {
        m_notifications->add("No macro recorded (press m to start/stop recording)", "WARNING");
        return;
    }
    if (!m_menuMacro.approved()) {
        const auto& steps = m_menuMacro.steps();
        std::string text = trCount("This loaded macro has {0} step. Read it before it plays:",
                                   "This loaded macro has {0} steps. Read them before it plays:",
                                   static_cast<long long>(steps.size()));
        text += "\n" + printable(m_macroFile.string()) + "\n";
        for (size_t i = 0; i < steps.size(); ++i) text += "\n" + std::to_string(i + 1) + ". " + describe(steps[i]);
        if (!agree(*m_screen, tr("Play Macro"), text, tr("Play"))) return;
        m_menuMacro.approve();
    }
    m_allowedPlans.clear();
    m_menuMacro.play();
    m_notifications->add("Playing the macro (Esc stops it)", "INFO");
}

void StatusCommand::saveMacro() {
    if (m_menuMacro.recording()) m_menuMacro.stop();
    if (m_menuMacro.empty()) return;
    const FileKind& kind = macroKind();
    fs::path path = m_macroFile;
    while (true) {
        const auto picked = chooseSavePath(*m_screen, kind, m_startDirectory, path);
        if (!picked) return;
        path = *picked;
        if (saveFile(*m_screen, kind, path, m_macroFile, m_menuMacro.write())) break;
        if (!std::cin) return;
    }
    m_macroFile = path;
    m_menuMacro.markSaved();
    m_notifications->add("Macro saved: " + shortName(path), "SUCCESS");
}

bool StatusCommand::browseAnyFile() {
    browser::HostFiles files;
    browser::Request request;
    request.title = tr("Browse Files");
    request.action = tr("Select");
    request.folder = m_startDirectory;
    request.otherwise = folderPath(glia::util::expandUser("~"));
    request.places = hostPlaces(m_startDirectory);
    const auto picked = browser::browse(*m_screen, files, std::move(request));
    if (!picked) return true;

    const fs::path path(*picked);
    std::string content;
    if (glia::util::readUserFile(path, content, Macro::kLargestFile).empty()) {
        if (Macro::recognizes(content)) {
            openMacro(path);
            return true;
        }
        if (configuration::owns(path, content)) {
            openConfiguration(path);
            return true;
        }
    }
    m_fileToShow = *picked;  // once the page is left, as that can be declined
    return false;
}

// For a field, by its key, or a prompt, by its label.
std::optional<std::string> StatusCommand::browseFor(const std::string& id, const std::string& text) {
    browser::HostFiles host;
    browser::ContainerFiles container(*m_container);
    browser::Request request;
    request.action = tr("Select");
    bool inContainer = false;
    std::string typed = trim(text);
    std::string prefix;

    if (id == m_diff.original.key || id == m_diff.modified.key) {
        const DiffViewer::Side& side = id == m_diff.original.key ? m_diff.original : m_diff.modified;
        inContainer = side.source == DiffViewer::Source::Container;
        for (const std::string named : {"host:", "container:"}) {
            if (!startsWith(typed, named)) continue;
            prefix = named;
            inContainer = named == "container:";
            typed = trim(typed.substr(named.size()));
        }
        request.title = tr(side.label) + ": " + (inContainer ? tr("Container") : tr("Host"));
    } else if (id == "Plan file path") {
        request.title = tr("Plan file");
        request.mode = browser::Mode::Create;
        request.extensions = {".md", ".markdown", ".txt"};
        if (typed.empty() && m_planning) typed = m_planning->filePath().string();
    } else if (id == "Update Local: source directory" || id == "Update Local: local directory" || id == "VisionLint source directory") {
        request.title = tr(id);
        request.takesFolders = true;
    } else if (id == "Sorrel checkouts file") {
        request.title = tr(id);
        request.takesFolders = true;
        request.extensions = {".md"};
    } else if (id == "VisionLint log file") {
        request.title = tr(id);
    } else if (id == "Enter filename (or leave blank for default)") {
        request.title = tr("Export to");
        request.action = tr("Save");
        request.mode = browser::Mode::Save;
        request.confirmsReplace = true;
    } else {
        bool found = false;
        for (const auto& field : ContainerWorkspace::fieldInfo()) found = found || (id == field.key && field.configKey == "copy_path");
        if (!found) return std::nullopt;
        request.title = tr("Path in the container");
        request.takesFolders = true;
        inContainer = true;
    }

    browser::Source& source = inContainer ? static_cast<browser::Source&>(container) : host;
    if (inContainer) {
        request.places = {{tr("Home"), "", false}, {"/", "/", false}, {"/tmp", "/tmp", false}};
        if (!typed.empty()) {
            const size_t slash = typed.rfind('/');
            request.folder = slash == std::string::npos ? "" : slash == 0 ? "/" : typed.substr(0, slash);
            request.name = slash == std::string::npos ? typed : typed.substr(slash + 1);
            // Both ~ and relative paths start at home, where listing starts.
            if (request.folder == "~") request.folder.clear();
            else if (startsWith(request.folder, "~/")) request.folder.erase(0, 2);
        }
    } else {
        request.folder = request.otherwise = m_startDirectory;
        request.places = hostPlaces(m_startDirectory);
        if (id == "Plan file path") {
            const std::string shared = PlanningEditor::defaultFilePath();
            request.places.insert(request.places.begin(), {fs::path(shared).filename().string(), folderPath(shared), true});
        }
        if (!typed.empty()) {
            const fs::path full(host.resolve(m_startDirectory, typed));
            std::error_code error;
            const bool folder = request.takesFolders && fs::is_directory(full, error);
            request.folder = folder ? full.string() : full.parent_path().string();
            if (!folder) request.name = full.filename().string();
        }
    }
    const auto picked = browser::browse(*m_screen, source, std::move(request));
    if (!picked) return std::nullopt;
    return prefix + *picked;
}

// Asks before any is turned on, with what it would run, unless title is empty as that was asked.
bool StatusCommand::setPluginsOff(const std::set<std::string>& off, const std::string& title) {
    if (!title.empty()) {
        std::string added;
        for (const auto& plugin : m_plugins) {
            if (m_pluginsOff.count(plugin.name) == 0 || off.count(plugin.name) > 0) continue;
            added += "\n  " + printable(plugin.name);
            for (const auto& command : plugin.commands) added += "\n    " + printable(command.name + ": " + command.target);
        }
        const std::string question = tr("These plugins are turned on, with the commands they run:") + added;
        if (!added.empty() && !agree(*m_screen, title, question, tr("Turn on"))) return false;
    }
    const std::string problem = plugins::saveTurnedOff(off);
    if (!problem.empty()) {
        say(*m_screen, tr("Plugins"), trText(printable(problem)));
        return false;
    }
    m_pluginsOff = off;
    if (m_registry) m_registry->turnOffPlugins(off);
    m_notifications->add("Plugin selection saved", "SUCCESS");
    return true;
}

void StatusCommand::selectPlugins() {
    const Frame page = m_screen->page();
    const Style style = m_screen->style();
    auto off = m_pluginsOff;
    const bool tissdbOn = tissdb_plugin::isOn();
    bool tissdbWanted = tissdbOn;
    const auto dialog = [&] {
        const int width = std::min(70, m_screen->popupColumns());
        std::ostringstream body;
        // Built into glia: turning it on installs TissDB, and off exports the database.
        body << style.paint(&Theme::header, tr("Built in")) << "\n";
        const std::string tissdbHelp = tr("{0}: x, Space or Enter turns it on or off.", {tissdb_plugin::kName});
        body << link(kTissdbRow, tissdbHelp, padText(fitText((tissdbWanted ? "[x] " : "[ ] ") + std::string(tissdb_plugin::kName), width), width)) << "\n";
        for (const auto& row : wrapText(tr("Keep the data directory in a TissDB database."), std::max(4, width - 6))) {
            body << "      " << style.paint(&Theme::dim, row) << "\n";
        }
        for (const auto& row : wrapText(printable(tissdb_plugin::describe()), std::max(4, width - 6))) {
            body << "      " << style.paint(&Theme::dim, row) << "\n";
        }
        body << "\n" << style.paint(&Theme::header, tr("Installed")) << "\n";
        for (size_t i = 0; i < m_plugins.size(); ++i) {
            const auto& plugin = m_plugins[i];
            const std::string box = off.count(plugin.name) > 0 ? "[ ] " : "[x] ";
            const std::string help = tr("{0}: x, Space or Enter turns it on or off.", {printable(plugin.name)});
            body << link(kPluginPrefix + std::to_string(i), help, padText(fitText(box + printable(plugin.name), width), width)) << "\n";
            for (const auto& command : plugin.commands) {
                for (const auto& row : wrapText(printable(command.name + ": " + command.target), std::max(4, width - 6))) {
                    body << "      " << style.paint(&Theme::dim, row) << "\n";
                }
            }
        }
        if (m_plugins.empty()) {
            const std::string where = (fs::path(glia::util::gliaHome()) / "plugins").string();
            for (const auto& row : wrapWords(tr("No plugins are installed. Put their XML files here and start Glia again:"), width)) {
                body << row << "\n";
            }
            for (const auto& row : wrapText(printable(where), width)) body << style.paint(&Theme::dim, row) << "\n";
        }
        Popup popup;
        popup.title = tr("Plugins");
        popup.body = body.str();
        popup.buttons = {{"n", tr("Cancel"), tr("Go back. Nothing is changed."), false}};
        if (!m_plugins.empty()) popup.buttons.push_back({"a", tr("All or none"), tr("Turn every plugin on, or off if they all are on."), false});
        popup.buttons.push_back({"y", tr("Apply"), tr("Use the selection now and from now on."), true});
        popup.focus = m_plugins.empty() ? kTissdbRow : kPluginPrefix + "0";
        Frame frame = page;
        frame.popup = popup;
        frame.fields.clear();
        frame.help = tr("Up/Down picks a plugin and x turns it on or off. y applies, Esc goes back.");
        return frame;
    };

    while (std::cin) {
        std::string key = m_screen->ask(dialog(), "", dialog);
        if (key == "x" || key == "X" || key == " ") key = m_screen->focus;
        if (key.empty() || key == "n" || key == "N") break;
        if (key == "a" || key == "A") {
            bool allOn = true;
            for (const auto& plugin : m_plugins) allOn = off.erase(plugin.name) == 0 && allOn;
            if (allOn) {
                for (const auto& plugin : m_plugins) off.insert(plugin.name);
            }
        } else if (key == "y" || key == "Y") {
            m_screen->show(page);
            // What one runs can be out of view in the dialog, so turning one on asks with all of it.
            if (off != m_pluginsOff && !setPluginsOff(off, tr("Plugins"))) continue;
            if (tissdbWanted != tissdbOn) switchTissdb(tissdbWanted, [&] { const Frame shown = page; return shown; });
            m_screen->show(page);
            return;
        } else if (key == kTissdbRow) {
            tissdbWanted = !tissdbWanted;
        } else if (startsWith(key, kPluginPrefix)) {
            for (size_t i = 0; i < m_plugins.size(); ++i) {
                if (key != kPluginPrefix + std::to_string(i)) continue;
                if (off.erase(m_plugins[i].name) == 0) off.insert(m_plugins[i].name);
            }
        }
    }
    m_screen->show(page);
}

// Installs TissDB or restores it, or exports it and turns it off, telling each step.
void StatusCommand::switchTissdb(bool on, const std::function<Frame()>& page) {
    const auto raw = m_screen->hold();
    DialogConversation conversation(*m_screen, *m_notifications, page);
    const auto outcome = on ? tissdb_plugin::turnOn(conversation, glia::util::findRepoRoot()) : tissdb_plugin::turnOff(conversation);
    if (!outcome.problem.empty()) m_notifications->add(std::string("TissDB plugin: couldn't turn it ") + (on ? "on" : "off"), "ERROR");
    else if (outcome.changed) m_notifications->add(std::string("TissDB plugin turned ") + (on ? "on" : "off"), "SUCCESS");
    else m_notifications->add("TissDB plugin: nothing was changed", "INFO");
    // Reads of the data directory go to the database, or to the files, from now on.
    glia::util::data::setSource(nullptr);
    tissdb_plugin::useDatabase();
}

// A loaded macro can be someone else's, so it asks before what writes without asking.
bool StatusCommand::allowStep(const MacroStep& step) {
    if (!m_menuMacro.fromFile()) return true;
    using Kind = MacroStep::Kind;
    const std::string key = glia::util::toLower(step.value);
    std::string question;
    std::string target;
    std::string planToEdit;

    if (step.kind == Kind::Input && step.place == "Container") {
        for (const auto& button : ContainerWorkspace::buttonInfo()) {
            if (glia::util::toLower(button.key) != key) continue;
            question = tr("The macro presses {0} on the Container panel.", {tr(button.label)});
            for (const auto& field : ContainerWorkspace::fieldInfo()) {
                target += "\n" + tr(field.label) + ": " + printable(m_container->fields.*field.value);
            }
            target += "\n" + tr("Host:") + " " + printable(fs::current_path().string());
        }
    } else if (step.kind == Kind::Prompt && step.place == "Plan file path") {
        question = tr("The macro opens or creates a plan file.");
        target = "\n" + printable(trim(step.value).empty() ? PlanningEditor::defaultFilePath() : step.value);
    } else if (step.kind == Kind::Input && step.place == "Plan" && startsWith(step.value, "file:")) {
        question = tr("The macro opens or creates a plan file.");
        const std::string path = trim(step.value.substr(5));
        target = "\n" + printable(path.empty() ? PlanningEditor::defaultFilePath() : path);
    } else if (step.kind == Kind::Prompt && step.place == "Enter filename (or leave blank for default)") {
        question = tr("The macro writes an export to a file.");
        target = "\n" + printable(step.value.empty() ? "glia_export_*" : step.value);
    } else if ((step.kind == Kind::Prompt && !trim(step.value).empty() &&
                (startsWith(step.place, "Update Local: ") || startsWith(step.place, "VisionLint ") ||
                 step.place == "Sorrel checkouts file")) ||
               (step.kind == Kind::Input && step.place == "Sips" && startsWith(step.value, "file:")) ||
               (step.kind == Kind::Input && step.place == "VisionLint" &&
                (startsWith(step.value, "log:") || startsWith(step.value, "src:")))) {
        question = tr("The macro gives a path to Sips, VisionLint or Update Local.");
        target = "\n" + printable(step.value);
    } else if (step.kind == Kind::Input && startsWith(step.value, kOpenPrefix)) {
        question = tr("The macro opens a file in Diff.");
        target = "\n" + printable(step.value.substr(kOpenPrefix.size()));
    } else if (step.kind == Kind::Field && (step.place == m_diff.original.key || step.place == m_diff.modified.key) &&
               !trim(step.value).empty()) {
        // On Windows even reading a network path sends credentials to its server.
        question = tr("The macro opens a file in Diff.");
        target = "\n" + printable(step.value);
    } else if (m_planning) {
        bool edits = step.kind == Kind::Type;
        if (step.kind == Kind::Key) {
            for (const char* writing : {"enter", "backspace", "delete", "save", "undo", "redo"}) edits = edits || key == writing;
        }
        if (step.kind == Kind::Input && step.place == "Plan") {
            for (const char* writing : {"w", "ctrl:s", "u", "y"}) edits = edits || key == writing;
            for (const char* writing : {"set:", "ins:", "add:", "del:", "c:"}) edits = edits || startsWith(step.value, writing);
        }
        if (edits) {
            planToEdit = m_planning->filePath().string();
            if (m_allowedPlans.count(planToEdit) > 0) return true;
            question = tr("The macro edits this plan.");
            target = "\n" + printable(planToEdit);
        }
    }
    if (question.empty()) return true;
    if (!agree(*m_screen, tr("Play Macro"), question + target + "\n" + tr("Continue?"), tr("Continue"))) return false;
    if (!planToEdit.empty()) m_allowedPlans.insert(planToEdit);
    return true;
}

}
