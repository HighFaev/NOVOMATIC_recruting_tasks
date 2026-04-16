#include "log_analyzer/log_analyzer.hpp"

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace {

using log_analyzer::LogEntry;
using log_analyzer::LogLevel;
using log_analyzer::LogQuery;
using log_analyzer::LogQueryEngine;
using log_analyzer::TimePoint;
using log_analyzer::TimeRange;

std::optional<LogLevel> parseLevel(const std::string& value) {
    if (value == "INFO") return LogLevel::INFO;
    if (value == "WARN") return LogLevel::WARN;
    if (value == "ERROR") return LogLevel::ERROR;
    if (value == "UNKNOWN") return LogLevel::UNKNOWN;
    return std::nullopt;
}

std::string levelToString(LogLevel level) {
    switch (level) {
        case LogLevel::INFO: return "INFO";
        case LogLevel::WARN: return "WARN";
        case LogLevel::ERROR: return "ERROR";
        case LogLevel::UNKNOWN: break;
    }
    return "UNKNOWN";
}

std::string formatTimestamp(TimePoint timePoint) {
    const std::time_t rawTime = std::chrono::system_clock::to_time_t(timePoint);
    std::tm utcTime{};
#ifdef _WIN32
    gmtime_s(&utcTime, &rawTime);
#else
    gmtime_r(&rawTime, &utcTime);
#endif
    std::ostringstream stream;
    stream << std::put_time(&utcTime, "%Y-%m-%dT%H:%M:%S");
    return stream.str();
}

void printUsage() {
    std::cout <<
        "Usage:\n"
        "  log_analyzer_app <log-file> [--level LEVEL] [--source SOURCE]\n"
        "                              [--message TEXT] [--from ISO_TS] [--to ISO_TS]\n"
        "\n"
        "  --from / --to may be used independently to make the range half-open.\n"
        "\n"
        "Examples:\n"
        "  log_analyzer_app sample_logs.txt --source AuthService\n"
        "  log_analyzer_app sample_logs.txt --level ERROR --from 2023-10-25T10:00:00"
                                                        " --to 2023-10-25T10:10:00\n"
        "  log_analyzer_app sample_logs.txt --to 2023-10-25T10:10:00\n"
        "  log_analyzer_app sample_logs.txt --message Transaction\n";
}

std::optional<std::vector<std::string>> readLines(const std::string& path) {
    std::ifstream input(path);
    if (!input.is_open()) {
        return std::nullopt;
    }
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty()) {
            lines.push_back(std::move(line));
        }
    }
    return lines;
}

std::optional<LogQuery> parseArguments(int argc, char** argv, std::string& logFilePath) {
    if (argc < 2) {
        return std::nullopt;
    }

    logFilePath = argv[1];
    LogQuery query;
    std::optional<TimePoint> from;
    std::optional<TimePoint> to;

    for (int i = 2; i < argc; ++i) {
        const std::string flag = argv[i];
        if (i + 1 >= argc) {
            return std::nullopt;
        }
        const std::string value = argv[++i];

        if (flag == "--level") {
            const auto level = parseLevel(value);
            if (!level) return std::nullopt;
            query.level = *level;
        } else if (flag == "--source") {
            query.source = value;
        } else if (flag == "--message") {
            query.messageContains = value;
        } else if (flag == "--from") {
            from = log_analyzer::parseIsoTimestamp(value);
            if (!from) return std::nullopt;
        } else if (flag == "--to") {
            to = log_analyzer::parseIsoTimestamp(value);
            if (!to) return std::nullopt;
        } else {
            return std::nullopt;
        }
    }

    if (from || to) {
        TimeRange range;
        range.from = from.value_or(TimePoint::min());
        range.to = to.value_or(TimePoint::max());
        query.timeRange = range;
    }

    return query;
}

void printEntry(const LogEntry& entry) {
    std::cout << '[' << formatTimestamp(entry.timestamp) << "] "
              << '[' << levelToString(entry.level) << "] "
              << '[' << entry.source << "] "
              << entry.message << '\n';
}

}

int main(int argc, char** argv) {
    std::string logFilePath;
    const auto queryOpt = parseArguments(argc, argv, logFilePath);
    if (!queryOpt) {
        printUsage();
        return EXIT_FAILURE;
    }

    const auto linesOpt = readLines(logFilePath);
    if (!linesOpt) {
        std::cerr << "Could not open file: " << logFilePath << '\n';
        return 2;
    }

    const LogQueryEngine engine = LogQueryEngine::fromLines(*linesOpt);
    const auto matches = engine.query(*queryOpt);

    std::cout << "Matched entries: " << matches.size() << '\n';
    for (const auto& entry : matches) {
        printEntry(entry);
    }
    return EXIT_SUCCESS;
}
