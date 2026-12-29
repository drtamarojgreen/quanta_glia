#include "try_alternatives.h"
#include "environment.h"
#include <cctype>
#include <fstream>
#include <iterator>
#include <sstream>
#include <vector>
#include <iostream>

static std::string readWhole(const std::string& file) {
    std::ifstream in(file, std::ios::binary);
    const std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return content;
}

static void writeWhole(const std::string& file, const std::string& content) {
    std::ofstream out(file, std::ios::binary);
    out << content;
}

// A file as its lines, written back with the line endings and the last line break that it had.
struct TextFile {
    std::vector<std::string> lines;
    std::string newline = "\n";
    bool endsWithNewline = true;

    explicit TextFile(const std::string& file) {
        const std::string content = readWhole(file);
        if (content.find("\r\n") != std::string::npos) newline = "\r\n";
        endsWithNewline = content.empty() || content.back() == '\n';
        std::istringstream in(content);
        for (std::string line; std::getline(in, line);) {
            if (newline.size() > 1 && !line.empty() && line.back() == '\r') line.pop_back();
            lines.push_back(line);
        }
    }

    void save(const std::string& file) const {
        std::string content;
        for (size_t i = 0; i < lines.size(); ++i) {
            content += lines[i];
            if (i + 1 < lines.size() || endsWithNewline) content += newline;
        }
        writeWhole(file, content);
    }

    bool has(int line) const {
        const bool inside = line >= 0 && line < static_cast<int>(lines.size());
        return inside;
    }
};

// Helper for single line replacement
static void replaceSingleLine(const std::string& file, int lineNumber, const std::string& newText) {
    TextFile text(file);
    if (!text.has(lineNumber)) return;
    text.lines[lineNumber] = newText;
    text.save(file);
}

// Helper for range replacement
static void replaceLineRange(const std::string& file, int startLine, int endLine, const std::string& newText) {
    TextFile text(file);
    if (startLine == 0 && text.lines.empty()) { // Special case for empty file and inserting at line 0
        text.lines.push_back(newText);
    } else if (text.has(startLine) && text.has(endLine) && endLine >= startLine) {
        text.lines.erase(text.lines.begin() + startLine, text.lines.begin() + endLine + 1);
        text.lines.insert(text.lines.begin() + startLine, newText);
    } else return;
    text.save(file);
}

// Helper for inserting a line
static void insertLine(const std::string& file, int lineNumber, const std::string& textToInsert) {
    TextFile text(file);
    if (lineNumber < 0 || lineNumber > static_cast<int>(text.lines.size())) return; // size() is for inserting at end
    text.lines.insert(text.lines.begin() + lineNumber, textToInsert);
    text.save(file);
}

// Helper for appending to a line
static void appendToLine(const std::string& file, int lineNumber, const std::string& textToAppend) {
    TextFile text(file);
    if (!text.has(lineNumber)) return;
    text.lines[lineNumber] += textToAppend;
    text.save(file);
}

// Helper for substring replacement in a line, of whole words only if they are asked for
static void replaceSubstringInLine(const std::string& file,
                                   int lineNumber,
                                   const std::string& findText,
                                   const std::string& replaceText,
                                   bool wholeWords = false) {
    if (findText.empty()) return;
    TextFile text(file);
    if (!text.has(lineNumber)) return;
    std::string& targetLine = text.lines[lineNumber];
    const auto inWord = [&](size_t at) {
        const bool part = at < targetLine.size() && (std::isalnum(static_cast<unsigned char>(targetLine[at])) || targetLine[at] == '_');
        return part;
    };
    size_t pos = 0;
    while ((pos = targetLine.find(findText, pos)) != std::string::npos) {
        if (wholeWords && ((pos > 0 && inWord(pos - 1)) || inWord(pos + findText.length()))) {
            pos += findText.length();
            continue;
        }
        targetLine.replace(pos, findText.length(), replaceText);
        pos += replaceText.length();
    }
    text.save(file);
}

// Helper for global substring replacement in a file
static void replaceSubstringInFile(const std::string& file,
                                   const std::string& findText,
                                   const std::string& replaceText) {
    if (findText.empty()) return;

    std::string content = readWhole(file);
    size_t pos = 0;
    while ((pos = content.find(findText, pos)) != std::string::npos) {
        content.replace(pos, findText.length(), replaceText);
        pos += replaceText.length();
    }
    writeWhole(file, content);
}

#include "create_reports.h"
#include <filesystem>

// The name comes from a log, which can be anyone's.
static bool staysInside(const std::string& directory, const std::string& file) {
    namespace fs = std::filesystem;
    std::error_code error;
    const fs::path root = fs::weakly_canonical(directory, error);
    if (error) return false;
    const fs::path target = fs::weakly_canonical(file, error);
    if (error) return false;
    const fs::path relative = target.lexically_relative(root);
    const bool inside = !relative.empty() && *relative.begin() != "..";
    return inside;
}

// The file that a log names, from the top of the project. Compilers often give the whole path.
static std::string withinProject(const std::string& projectSourceDir, const std::string& filename) {
    namespace fs = std::filesystem;
    const fs::path named(filename);
    if (!named.is_absolute()) return filename;
    std::error_code error;
    const fs::path root = fs::weakly_canonical(projectSourceDir, error);
    if (error) return filename;
    const fs::path file = fs::weakly_canonical(named, error);
    if (error) return filename;
    const fs::path relative = file.lexically_relative(root);
    if (relative.empty() || *relative.begin() == "..") return "";
    return relative.string();
}

void TryAlternatives::execute(const std::string& tempBaseDir, const std::string& projectSourceDir, const std::vector<Alternative>& alternatives) {
    for (const auto& alt : alternatives) {
        if (alt.filename.empty()) {
            std::cerr << "Skipped a finding that names no file: " << alt.name << "\n";
            continue;
        }
        const std::string filename = withinProject(projectSourceDir, alt.filename);
        if (filename.empty()) {
            std::cerr << "Skipped a file outside the project: " << alt.filename << "\n";
            continue;
        }

        Environment env(tempBaseDir);
        env.copySource(projectSourceDir);

        const std::string currentTargetFile = env.workingDir + "/" + filename;
        if (!staysInside(env.workingDir, currentTargetFile)) {
            std::cerr << "Skipped a file outside the project: " << alt.filename << "\n";
            continue;
        }
        std::error_code error;
        if (!std::filesystem::is_regular_file(currentTargetFile, error)) {
            std::cerr << "Skipped a file that the project doesn't have: " << alt.filename << "\n";
            continue;
        }

        std::string behavior = "";
        auto it = alternativeTypes.find(alt.type);
        if (it != alternativeTypes.end()) {
            behavior = it->second.behavior;
        }

        const std::string before = readWhole(currentTargetFile);
        if (behavior == "substring_replace_global") {
            replaceSubstringInFile(currentTargetFile, alt.findText, alt.replaceText);
        } else if (alt.type == "RENAME_SIMILAR" && behavior.empty()) {
            replaceSubstringInLine(currentTargetFile, alt.startLine, alt.findText, alt.replaceText, true);
        } else if (alt.type == "INSERT_DEBUG" && behavior.empty()) {
            insertLine(currentTargetFile, alt.startLine, alt.newText);
        } else if (!alt.findText.empty() && alt.type != "RENAME_SIMILAR") {
            replaceSubstringInLine(currentTargetFile, alt.startLine, alt.findText, alt.replaceText);
        } else if (behavior == "append" || alt.type == "ADD_SEMICOLON") {
            appendToLine(currentTargetFile, alt.startLine, alt.newText);
        } else if (behavior == "insert_at_top" || alt.type == "ADD_INCLUDE" || alt.type == "DISABLE_WARNING") {
            insertLine(currentTargetFile, 0, alt.newText);
        } else if (behavior == "replace_range" || alt.type == "REPLACE_RANGE") {
            replaceLineRange(currentTargetFile, alt.startLine, alt.endLine, alt.newText);
        } else if (behavior == "replace_line" || !alt.newText.empty()) {
            replaceSingleLine(currentTargetFile, alt.startLine, alt.newText);
        }

        // A build of what wasn't changed says nothing about the alternative.
        if (readWhole(currentTargetFile) != before) {
            int status = env.runCommand("make");
            bool success = (status == 0);
            CreateReports::appendReport("data/test_runs.csv", alt, success);
        }
    }
}
