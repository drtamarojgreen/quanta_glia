#include "test_helpers.h"
#include <fstream> // Required for std::ofstream
#include "config.h" // Include config header
#include <iostream> // For std::cerr
#include <random>

// Helper to get the base directory for test run files
std::string getTestRunBaseDir() {
    Config testConfig = Config::load("data/config-test.yaml"); // Correct initialization
    // One for each run of the tests, as they count and remove what is in it.
    static const std::string run = std::to_string(std::random_device{}());
    std::string baseDir = testConfig.getString("temp_base_dir") + "/" + run;

    if (!fs::exists(baseDir)) {
        fs::create_directories(baseDir);
    }
    return baseDir;
}

// Helper to find the latest created run directory
fs::path findLatestRunDirectory() {
    fs::path latestDir;
    fs::file_time_type latestTime;

    // Search within the test run base directory
    for (const auto& entry : fs::directory_iterator(getTestRunBaseDir())) {
        if (entry.is_directory() && entry.path().filename().string().rfind("run_", 0) == 0) {
            auto fileTime = fs::last_write_time(entry.path());
            if (latestDir.empty() || fileTime > latestTime) {
                latestTime = fileTime;
                latestDir = entry.path();
            }
        }
    }
    return latestDir;
}

void setupTestSrcDir(const std::string& testSrcPath, const std::string& mainContent, const std::string& makefileContent) {
    if (fs::exists(testSrcPath)) {
        fs::remove_all(testSrcPath);
    }
    fs::create_directories(testSrcPath); // Use create_directories for nested paths

    // Create a dummy main.cpp
    std::ofstream mainOut(testSrcPath + "/main.cpp");
    mainOut << mainContent;
    mainOut.close();

    // Create a dummy Makefile
    std::ofstream makeOut(testSrcPath + "/Makefile");
    makeOut << makefileContent;
    makeOut.close();
}

void cleanupTestSrcDir(const std::string& testSrcPath) {
    if (fs::exists(testSrcPath)) {
        fs::remove_all(testSrcPath);
    }
}