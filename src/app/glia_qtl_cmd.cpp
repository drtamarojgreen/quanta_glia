#include "glia_qtl_cmd.h"
#include "../util/xml_parser.h"
#include "../util/data_files.h"
#include "../util/fs_utils.h"
#include "../util/string_utils.h"
#include "../cli/cli.h"
#include "command_loader.h"
#include <iostream>
#include <fstream>
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <map>
#include <regex>
#include <sstream>
#include <thread>
#include <vector>
#include <set>

namespace fs = std::filesystem;

namespace glia::app {

namespace {
// The tasks, from the records of the TissDB plugin when it keeps the data directory. held is false
// when it doesn't, and the file is read.
std::string tasksFromRecords(const std::string& path, std::vector<QtlTask>& tasks, bool& held) {
    namespace data = glia::util::data;
    const auto taskRecords = data::records(path, "qtl_tasks");
    held = taskRecords.has_value();
    if (!held) return "";
    if (!taskRecords->problem.empty()) return taskRecords->problem;
    const auto symptoms = data::records(path, "qtl_symptoms");
    const auto remediations = data::records(path, "qtl_remediation_tasks");
    for (const auto* part : {&symptoms, &remediations}) {
        if (part->has_value() && !(*part)->problem.empty()) return (*part)->problem;
    }
    const auto at = [](const data::Record& record, const char* column) {
        const auto found = record.find(column);
        return found == record.end() ? std::string() : found->second;
    };
    for (const auto& record : taskRecords->records) {
        QtlTask task;
        task.id = at(record, "task_id");
        task.title = at(record, "title");
        task.description = at(record, "error_description");
        task.category = at(record, "category");
        task.priority = at(record, "priority");
        for (const auto& symptom : symptoms ? symptoms->records : std::vector<data::Record>()) {
            if (at(symptom, "task_id") == task.id) task.symptoms.push_back(at(symptom, "text"));
        }
        for (const auto& remediation : remediations ? remediations->records : std::vector<data::Record>()) {
            if (at(remediation, "task_id") == task.id) task.remediationTasks.push_back(at(remediation, "text"));
        }
        tasks.push_back(task);
    }
    return "";
}
}

glia::core::CommandResult QtlCommand::execute(const std::vector<std::string>& args) {
    std::string qtlPath = glia::util::findRepoRoot() + "/data/qtl.xml";
    std::vector<QtlTask> tasks;
    bool held = false;
    const std::string problem = tasksFromRecords(qtlPath, tasks, held);
    if (!problem.empty()) return {glia::core::ExitCode::InternalFailure, problem};
    if (!held) tasks = loadQtlTasks(qtlPath);

    analyzeRepository(tasks);

    std::string output = formatTaskList(tasks);

    std::string filename;
    auto filenameOpt = m_options.find("--filename");
    if (filenameOpt != m_options.end()) {
        if (filenameOpt->second.empty()) return {glia::core::ExitCode::UsageError, "--filename needs a file name"};
        filename = filenameOpt->second;
    }
    for (size_t i = 0; filename.empty() && i < args.size(); ++i) {
        if (args[i].find("--filename=") == 0) {
            filename = args[i].substr(11);
            break;
        }
        if (args[i] == "--filename" && i + 1 < args.size()) {
            filename = args[i+1];
            break;
        }
    }

    if (!filename.empty()) {
        std::ofstream outFile(filename);
        if (outFile.is_open()) {
            outFile << output;
            outFile.close();
            return {glia::core::ExitCode::Success, "Task list saved to " + filename};
        } else {
            return {glia::core::ExitCode::InternalFailure, "Failed to open file for writing: " + filename};
        }
    }

    std::cout << output << std::endl;
    return {glia::core::ExitCode::Success, "Analysis complete"};
}

std::vector<QtlTask> QtlCommand::loadQtlTasks(const std::string& path) {
    std::vector<QtlTask> tasks;
    auto root = glia::util::XmlParser::parse(path);
    if (!root) return tasks;

    for (const auto& child : root->children) {
        if (child->name == "qtl:Task") {
            QtlTask task;
            task.id = child->getAttribute("id");
            for (const auto& sub : child->children) {
                if (sub->name == "qtl:Title") task.title = sub->content;
                else if (sub->name == "qtl:ErrorDescription") task.description = sub->content;
                else if (sub->name == "qtl:Category") task.category = sub->content;
                else if (sub->name == "qtl:Priority") task.priority = sub->content;
                else if (sub->name == "qtl:Symptoms") {
                    for (const auto& sym : sub->children) {
                        if (sym->name == "qtl:Symptom") task.symptoms.push_back(sym->content);
                    }
                }
                else if (sub->name == "qtl:RemediationTasks") {
                    for (const auto& rem : sub->children) {
                        if (rem->name == "qtl:RemediationTask") task.remediationTasks.push_back(rem->content);
                    }
                }
            }
            tasks.push_back(task);
        }
    }
    return tasks;
}

void QtlCommand::analyzeRepository(std::vector<QtlTask>& tasks) {
    std::string rulesPath = glia::util::findRulesXml();
    auto globals = CommandLoader::loadGlobals(rulesPath);
    std::string root = glia::util::findRepoRoot();

    // Define symptom to regex mapping (mapping task symptom strings to detection patterns)
    std::map<std::string, std::regex> symptomPatterns = {
        {"TODO comments", std::regex("TODO|FIXME")},
        {"Empty catch blocks", std::regex("catch\\s*\\([^\\)]*\\)\\s*\\{\\s*\\}")},
        {"assert(true)", std::regex("assert\\s*\\(\\s*(true|1|!false|!!true)\\s*\\)")},
        {"return true;", std::regex("return\\s+true\\s*;")},
        {"return nullptr;", std::regex("return\\s+nullptr\\s*;")},
        {"Embedded file paths", std::regex("\"[a-zA-Z0-9_/]+\\.[a-zA-Z0-9]+\"")},
        {"Assuming Linux-only commands", std::regex("\\b(ls|cd|mkdir|rm|cp|mv|grep|cat|chmod|chown)\\b")},
        {"Raw Pointer Management", std::regex("\\b(new\\s+[^\\(;]+|delete\\s+[^;]+)\\b")},
        {"TODO|FIXME", std::regex("TODO|FIXME")},
        {"Empty Catch Block", std::regex("catch\\s*\\([^\\)]*\\)\\s*\\{\\s*\\}")},
        {"Meaningless Assertion", std::regex("assert\\s*\\(\\s*(true|1|!false|!!true)\\s*\\)")},
        {"boilerplate|skeletal|placeholder|stub", std::regex("boilerplate|skeletal|placeholder|stub", std::regex::icase)},
        {"as an AI language model|certainly, I can help", std::regex("as an AI language model|certainly, I can help", std::regex::icase)}
    };

    // Each symptom is made ready once, rather than for each file: a symptom with a pattern of
    // its own, a phrase without regular expression syntax, which is looked for as text in either
    // case, or a regular expression in either case. Most symptoms are phrases, and finding one
    // as text gives what the regular expression did, many times faster.
    struct Matcher {
        enum class Kind { Pattern, Phrase, Expression, Invalid } kind = Kind::Invalid;
        const std::regex* pattern = nullptr;
        std::string phrase;  // in lower case
        std::regex expression;
    };
    const auto lowerAscii = [](std::string text) {
        for (char& c : text) {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        return text;
    };
    std::map<std::string, Matcher> matchers;
    bool phrases = false;
    for (const auto& task : tasks) {
        for (const auto& symptom : task.symptoms) {
            if (matchers.count(symptom)) continue;
            Matcher matcher;
            const auto mapped = symptomPatterns.find(symptom);
            if (mapped != symptomPatterns.end()) {
                matcher.kind = Matcher::Kind::Pattern;
                matcher.pattern = &mapped->second;
            } else if (!symptom.empty() && symptom.find_first_of(".^$|()[]{}*+?\\") == std::string::npos) {
                matcher.kind = Matcher::Kind::Phrase;
                matcher.phrase = lowerAscii(symptom);
                phrases = true;
            } else {
                try {
                    matcher.expression = std::regex(symptom, std::regex::icase);
                    matcher.kind = Matcher::Kind::Expression;
                } catch (const std::regex_error&) {
                    matcher.kind = Matcher::Kind::Invalid;
                    std::cerr << "Skipping QTL symptom with an invalid pattern: " << symptom << "\n";
                }
            }
            matchers.emplace(symptom, std::move(matcher));
        }
    }

    std::vector<fs::path> files;
    glia::util::forEachSourceFile(root, globals.ignoredDirs, globals.extensions, true, [&](const fs::path& filePath) {
        if (filePath.filename() != "qtl_output.txt") files.push_back(filePath);
    });

    // What a file adds to each task, and what is said about it, kept until all are read so that
    // the report is in the same order whichever thread read which file.
    struct FileResult {
        std::vector<int> added;
        std::string said;
    };
    const auto scan = [&](const fs::path& filePath) {
        FileResult result;
        result.added.assign(tasks.size(), 0);
        std::ifstream file(filePath);
        if (!file.is_open()) return result;
        std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        const std::string lowered = phrases ? lowerAscii(content) : std::string();
        std::ostringstream said;

        // Several tasks share symptoms, so what each finds in this file is kept.
        std::map<std::string, int> counts;
        for (size_t t = 0; t < tasks.size(); ++t) {
            for (const auto& symptom : tasks[t].symptoms) {
                const Matcher& matcher = matchers.at(symptom);
                auto known = counts.find(symptom);
                if (known == counts.end()) {
                    int count = 0;
                    if (matcher.kind == Matcher::Kind::Pattern) {
                        count = static_cast<int>(glia::util::findViolations(symptom, content, *matcher.pattern).size());
                    } else if (matcher.kind == Matcher::Kind::Phrase) {
                        count = lowered.find(matcher.phrase) != std::string::npos ? 1 : 0;
                    } else if (matcher.kind == Matcher::Kind::Expression) {
                        count = std::regex_search(content, matcher.expression) ? 1 : 0;
                    }
                    known = counts.emplace(symptom, count).first;
                }
                if (known->second == 0) continue;
                if (matcher.kind == Matcher::Kind::Pattern) {
                    said << "DEBUG: Found " << known->second << " violations for symptom: " << symptom << " in " << filePath.filename() << "\n";
                }
                result.added[t] += known->second;
            }
        }
        result.said = said.str();
        return result;
    };

    // The files are shared out among the processor's threads. The patterns are only read.
    std::vector<FileResult> results(files.size());
    std::atomic<size_t> nextFile{0};
    const auto work = [&] {
        for (size_t i = nextFile++; i < files.size(); i = nextFile++) results[i] = scan(files[i]);
    };
    const size_t threads = std::max<size_t>(1, std::min<size_t>(files.size(), std::thread::hardware_concurrency()));
    std::vector<std::thread> workers;
    for (size_t i = 1; i < threads; ++i) workers.emplace_back(work);
    work();
    for (auto& worker : workers) worker.join();

    for (const auto& result : results) {
        std::cout << result.said;
        for (size_t t = 0; t < tasks.size(); ++t) tasks[t].violationCount += result.added[t];
    }
    std::cout << std::flush;
}

std::string QtlCommand::formatTaskList(const std::vector<QtlTask>& tasks) {
    std::stringstream ss;
    ss << "==========================================================\n";
    ss << "           GLIA QUEUED TASK LIST (QTL) REPORT             \n";
    ss << "==========================================================\n\n";

    for (const auto& task : tasks) {
        if (task.violationCount > 0) {
            ss << "[" << task.id << "] " << task.title << " (" << task.priority << ")\n";
            ss << "Category: " << task.category << "\n";
            ss << "Status: " << task.violationCount << " potential violations detected\n";
            ss << "Description: " << task.description << "\n";
            ss << "Remediation Tasks:\n";
            for (const auto& rem : task.remediationTasks) {
                ss << "  [ ] " << rem << "\n";
            }
            ss << "\n----------------------------------------------------------\n\n";
        }
    }

    bool anyViolations = false;
    for (const auto& task : tasks) if (task.violationCount > 0) anyViolations = true;

    if (!anyViolations) {
        ss << "No major QTL violations detected in the current repository state.\n";
    }

    return ss.str();
}

}
