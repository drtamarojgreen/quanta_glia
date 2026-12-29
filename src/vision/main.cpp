#include "log_reader.h"
#include "analyze_lines.h"
#include "produce_resolutions.h"
#include "try_alternatives.h"
#include "config.h" // Include config header
#include <iostream> // For std::cerr
#include <string>   // For std::string
#include <filesystem> // For fs::create_directories
#include <fstream>
#include <utility>

namespace fs = std::filesystem; // Alias for filesystem

// Prints what the log holds, and tries nothing: a summary record for each count and a finding
// record for each entry, with tabs between the values. glia's VisionLint panel reads it.
static int printReport(const std::string& log) {
    std::vector<std::string> lines;
    if (log == "-") {
        lines = LogReader().readFromStdin();
    } else {
        std::error_code error;
        if (!fs::is_regular_file(log, error) || !std::ifstream(log).is_open()) {
            std::cerr << "Unable to read the log: " << log << "\n";
            return 2;
        }
        lines = LogReader().readFromFile(log);
    }
    const auto clean = [](std::string text) {
        for (char& c : text) {
            if (c == '\t' || c == '\r' || c == '\n') c = ' ';
        }
        while (!text.empty() && text.back() == ' ') text.pop_back();
        return text;
    };
    const auto result = AnalyzeLines().analyze(lines);
    const std::vector<std::pair<std::string, int>> counts = {
        {"errors", result.totalErrors}, {"warnings", result.warnings}, {"type", result.typeErrors},
        {"value", result.valueErrors}, {"syntax", result.syntaxErrors}, {"import", result.importErrors},
        {"other", result.otherErrors}};
    for (const auto& [name, count] : counts) std::cout << "summary\t" << name << "\t" << count << "\n";
    for (const auto& entry : result.entries) {
        std::cout << "finding\t" << entry.type << "\t" << clean(entry.filename) << "\t" << entry.lineNumber << "\t"
                  << clean(entry.text) << "\n";
    }
    return 0;
}

static bool isFile(const std::string& path) {
    std::error_code error;
    const bool file = fs::is_regular_file(path, error);
    return file;
}

static int tryLog(const std::string& log, const std::string& projectSourceDir) {
    if (log != "-" && !(isFile(log) && std::ifstream(log).is_open())) {
        std::cerr << "Unable to read the log: " << log << "\n";
        return 2;
    }
    if (!fs::is_directory(projectSourceDir)) {
        std::cerr << "The project's source directory doesn't exist: " << projectSourceDir << "\n";
        return 2;
    }

    // config.yaml and the three tables are the project's own settings, and each can be absent.
    std::string tempBaseDir = (fs::temp_directory_path() / "quanta_glia").string();
    if (isFile("config.yaml")) {
        const Config appConfig = Config::load("config.yaml");
        if (appConfig.has("temp_base_dir")) tempBaseDir = appConfig.getString("temp_base_dir");
    }
    fs::create_directories(tempBaseDir);
    const fs::path base = fs::canonical(tempBaseDir);
    const fs::path inProject = base.lexically_relative(fs::canonical(projectSourceDir));
    if (!inProject.empty() && *inProject.begin() != "..") {
        std::cerr << "temp_base_dir is inside the project, so the project can't be copied there: " << base.string() << "\n";
        return 2;
    }

    std::multimap<std::string, Resolution> resolutions;
    std::map<std::string, AlternativeType> altTypes;
    std::vector<ExtractionPattern> extractionPatterns;
    if (isFile("resolutions.yaml")) resolutions = Config::loadResolutions("resolutions.yaml");
    if (isFile("alternative_types.yaml")) altTypes = Config::loadAlternativeTypes("alternative_types.yaml");
    if (isFile("extraction_patterns.yaml")) extractionPatterns = Config::loadExtractionPatterns("extraction_patterns.yaml");

    const auto lines = log == "-" ? LogReader().readFromStdin() : LogReader().readFromFile(log);
    const auto result = AnalyzeLines().analyze(lines);

    ProduceResolutions resolver(resolutions, extractionPatterns);
    const auto alternatives = resolver.produce(result);

    TryAlternatives runner(altTypes);
    runner.execute(base.string(), projectSourceDir, alternatives);
    return 0;
}

int main(int argc, char* argv[]) {
    int code = 2;
    try {
        if (argc > 1 && std::string(argv[1]) == "--report") {
            if (argc == 3) {
                code = printReport(argv[2]);
            } else {
                std::cerr << "Usage: " << argv[0] << " --report <log_file_path_or_'-'for_stdin>\n";
                code = 1;
            }
        } else if (argc == 3) {
            code = tryLog(argv[1], argv[2]);
        } else {
            std::cerr << "Usage: " << argv[0] << " <log_file_path_or_'-'for_stdin> <project_source_directory_path>\n"
                      << "       " << argv[0] << " --report <log_file_path_or_'-'for_stdin>\n";
            code = 1;
        }
    } catch (const std::exception& error) {
        std::cerr << "visionlint: " << error.what() << "\n";
    }
    return code;
}
