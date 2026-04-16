#include <gtest/gtest.h>

#include "log_analyzer/log_analyzer.hpp"

#include <optional>
#include <string>
#include <vector>

using namespace log_analyzer;

namespace {

std::vector<std::string> sampleLines() {
    return {
        "[2023-10-25T10:00:00] [INFO] [AuthService] User logged in successfully",
        "[2023-10-25T10:05:12] [ERROR] [Database] Connection timeout",
        "[2023-10-25T10:15:30] [WARN] [AuthService] Multiple failed login attempts",
        "[2023-10-25T10:20:00] [ERROR] [Payment] Transaction rejected: insufficient funds",
        "[2023-10-25T10:25:00] [INFO] [Payment] Transaction 12345 processed",
    };
}

}

TEST(LogAnalyzer, FilterBySource) {
    auto engine = LogQueryEngine::fromLines(sampleLines());

    LogQuery q;
    q.source = std::string("AuthService");

    const auto result = engine.query(q);
    ASSERT_EQ(result.size(), static_cast<size_t>(2));
    EXPECT_EQ(result[0].source, "AuthService");
    EXPECT_EQ(result[1].source, "AuthService");
}

TEST(LogAnalyzer, SourceAndLevelAndTimeRange) {
    auto engine = LogQueryEngine::fromLines(sampleLines());

    auto fromOpt = parseIsoTimestamp("2023-10-25T10:00:00");
    auto toOpt = parseIsoTimestamp("2023-10-25T10:10:00");
    ASSERT_TRUE(fromOpt.has_value());
    ASSERT_TRUE(toOpt.has_value());

    LogQuery q;
    q.level = LogLevel::ERROR;
    q.timeRange = TimeRange{*fromOpt, *toOpt};

    const auto result = engine.query(q);
    ASSERT_EQ(result.size(), static_cast<size_t>(1));
    EXPECT_EQ(result[0].level, LogLevel::ERROR);
    EXPECT_EQ(result[0].source, "Database");
}

TEST(LogAnalyzer, PartialMessageSearch) {
    auto engine = LogQueryEngine::fromLines(sampleLines());

    LogQuery q;
    q.messageContains = std::string("Transaction");

    const auto result = engine.query(q);
    ASSERT_EQ(result.size(), static_cast<size_t>(2));
    EXPECT_NE(result[0].message.find("Transaction"), std::string::npos);
    EXPECT_NE(result[1].message.find("Transaction"), std::string::npos);
}

TEST(LogAnalyzer, ShortPartialMessageSearch) {
    auto engine = LogQueryEngine::fromLines(sampleLines());

    LogQuery q;
    q.messageContains = std::string("Tr");

    const auto result = engine.query(q);
    ASSERT_GE(result.size(), static_cast<size_t>(2));
}

TEST(LogAnalyzer, RejectsInvalidIsoTimestampValues) {
    EXPECT_FALSE(parseIsoTimestamp("2023-13-01T10:00:00").has_value());
    EXPECT_FALSE(parseIsoTimestamp("2023-02-29T10:00:00").has_value());
    EXPECT_FALSE(parseIsoTimestamp("2024-02-30T10:00:00").has_value());
    EXPECT_FALSE(parseIsoTimestamp("2023-10-25 10:00:00").has_value());
    EXPECT_FALSE(parseIsoTimestamp("2023-10-25T24:00:00").has_value());
}

TEST(LogAnalyzer, IgnoresMalformedLines) {
    // Garbage and partial lines must not crash or pollute the index.
    auto engine = LogQueryEngine::fromLines({
        "garbage with no brackets",
        "[2023-10-25T10:00:00] [INFO] [Web] OK",
        "[bad-timestamp] [INFO] [Web] something",
        "[2023-10-25T10:01:00] not a level after this",
    });
    LogQuery q;
    q.source = std::string("Web");
    EXPECT_EQ(engine.query(q).size(), 1u);
}

TEST(LogAnalyzer, OpenEndedTimeRangeFrom) {
    auto engine = LogQueryEngine::fromLines(sampleLines());
    LogQuery q;
    auto from = parseIsoTimestamp("2023-10-25T10:20:00");
    ASSERT_TRUE(from.has_value());
    q.timeRange = TimeRange{*from, TimePoint::max()};
    const auto out = engine.query(q);
    EXPECT_EQ(out.size(), 2u);
    for (const auto& e : out) EXPECT_GE(e.timestamp, *from);
}

