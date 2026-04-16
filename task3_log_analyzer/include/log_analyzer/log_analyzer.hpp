#pragma once

/**
 * @file
 * @brief Parse a bunch of log lines and answer queries against them.
 *
 * Expected log line format:
 * @code
 *   YYYY-MM-DDTHH:MM:SS [LEVEL] [source] message text
 * @endcode
 * where LEVEL is INFO, WARN or ERROR.
 */

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace log_analyzer {

/** @brief Severity levels we know about. */
enum class LogLevel { INFO, WARN, ERROR, UNKNOWN };

/** @brief Wall-clock timestamp parsed from a log line. */
using TimePoint = std::chrono::system_clock::time_point;

/** @brief One parsed log entry. */
struct LogEntry {
    TimePoint timestamp{};
    LogLevel level{LogLevel::UNKNOWN};
    std::string source;
    std::string message;
};

/** @brief Closed time interval [from, to]. */
struct TimeRange {
    TimePoint from{};
    TimePoint to{};
};

/**
 * @brief Filter passed to LogQueryEngine::query().
 *
 * All fields are optional. An empty query returns every entry. Non-empty
 * fields are combined with logical AND.
 */
struct LogQuery {
    std::optional<TimeRange> timeRange;         ///< Restrict by timestamp.
    std::optional<LogLevel> level;              ///< Restrict by log level.
    std::optional<std::string> source;          ///< Exact source match.
    std::optional<std::string> messageContains; ///< Substring search in the message.
};

/**
 * @brief Parse "YYYY-MM-DDTHH:MM:SS" as UTC.
 * @return The parsed time point, or std::nullopt if the input is broken.
 */
std::optional<TimePoint> parseIsoTimestamp(const std::string& timestamp);

/**
 * @brief Indexed log store.
 *
 * Holds the parsed entries plus a few small indices so each query is fast.
 * Building the engine is O(N log N); each query is roughly O(K), where K is
 * the size of the smallest matching index.
 */
class LogQueryEngine {
public:
    /** @brief Take ownership of an already-parsed list of entries. */
    explicit LogQueryEngine(std::vector<LogEntry> entries);

    /**
     * @brief Parse the given lines (skipping broken ones) and build the indices.
     */
    static LogQueryEngine fromLines(const std::vector<std::string>& lines);

    /**
     * @brief Run a query against the store.
     * @return Matching entries, sorted by timestamp ascending.
     */
    std::vector<LogEntry> query(const LogQuery& q) const;

private:
    static std::optional<LogEntry> parseLine(const std::string& line);

    void buildIndices();

    std::vector<LogEntry> entries_;

    /** @brief Indices into entries_, sorted by timestamp ascending. */
    std::vector<std::size_t> byTime_;

    /** @brief One bucket per LogLevel value, each bucket sorted ascending. */
    std::array<std::vector<std::size_t>, 4> byLevel_;

    /** @brief Source name -> sorted list of indices. */
    std::unordered_map<std::string, std::vector<std::size_t>> bySource_;

    /**
     * @brief 3-character substring -> sorted list of indices.
     *
     * Lets us cut down the candidate set very quickly for substring searches
     * of >= 3 chars. For shorter queires we fall back to a linear scan.
     */
    std::unordered_map<std::string, std::vector<std::size_t>> byTrigram_;
};

}
