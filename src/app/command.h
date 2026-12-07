#ifndef GLIA_APP_COMMAND_H
#define GLIA_APP_COMMAND_H
#include "../core/result.h"
#include "command_loader.h"
#include <map>
#include <string>
#include <vector>
#include <memory>

namespace glia::app {

class CommandRegistry;

class Command {
public:
    virtual ~Command() = default;
    // Rules-driven commands take these from rules.xml. Commands that also run without
    // rules, such as under sorrel, override them.
    virtual std::string name() const { return m_meta.name; }
    virtual std::string description() const { return m_meta.description; }
    virtual glia::core::CommandResult execute(const std::vector<std::string>& args) = 0;
    virtual void configure(const CommandMetadata& meta) { m_meta = meta; }
    void setRegistry(CommandRegistry* reg) { m_registry = reg; }
    void setOptions(const std::map<std::string, std::string>& options) { m_options = options; }
    const CommandMetadata& metadata() const { return m_meta; }
protected:
    CommandMetadata m_meta;
    CommandRegistry* m_registry = nullptr;
    std::map<std::string, std::string> m_options;
};

class CommandRegistry {
public:
    void registerCommand(std::unique_ptr<Command> cmd);
    Command* getCommand(const std::string& name);
    std::vector<std::string> listCommands() const;
private:
    std::vector<std::unique_ptr<Command>> commands;
};

class ExternalCommand : public Command {
public:
    glia::core::CommandResult execute(const std::vector<std::string>& args) override;
};
}
#endif
