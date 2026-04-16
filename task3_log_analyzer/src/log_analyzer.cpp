#include "log_analyzer/log_analyzer.hpp"

#include <algorithm>
#include <cctype>
#include <ctime>
#include <string>
#include <string_view>

namespace log_analyzer {

namespace {

std::vector<std::size_t> intersectSorted(const std::vector<std::size_t>& a,
                                         const std::vector<std::size_t>& b) {
    std::vector<std::size_t> out;
    if (a.empty() || b.empty()) return out;
    out.reserve(std::min(a.size(), b.size()));
    std::size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (a[i] == b[j]) { out.push_back(a[i]); ++i; ++j; }
        else if (a[i] < b[j]) ++i;
        else ++j;
    }
    return out;
}

std::time_t toTimeUtc(const std::tm& tmValue) {
    std::tm copy = tmValue;
#ifdef _WIN32
    return _mkgmtime(&copy);
#else
    return timegm(&copy);
#endif
}

std::size_t levelIndex(LogLevel l) {
    switch (l) {
        case LogLevel::INFO: return 0;
        case LogLevel::WARN: return 1;
        case LogLevel::ERROR: return 2;
        case LogLevel::UNKNOWN: return 3;
    }
    return 3;
}

LogLevel parseLevelToken(std::string_view token) {
    if (token == "INFO") return LogLevel::INFO;
    if (token == "WARN") return LogLevel::WARN;
    if (token == "ERROR") return LogLevel::ERROR;
    return LogLevel::UNKNOWN;
}

bool parseUInt(std::string_view text, int& out) {
    if (text.empty()) return false;
    int value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') return false;
        value = value * 10 + (c - '0');
    }
    out = value;
    return true;
}

}

std::optional<TimePoint> parseIsoTimestamp(const std::string& timestamp) {
    if (timestamp.size() != 19) return std::nullopt;
    if (timestamp[4] != '-' || timestamp[7] != '-' || timestamp[10] != 'T'
        || timestamp[13] != ':' || timestamp[16] != ':') {
        return std::nullopt;
    }

    int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
    std::string_view sv(timestamp);
    if (!parseUInt(sv.substr(0, 4), year)
        || !parseUInt(sv.substr(5, 2), month)
        || !parseUInt(sv.substr(8, 2), day)
        || !parseUInt(sv.substr(11, 2), hour)
        || !parseUInt(sv.substr(14, 2), minute)
        || !parseUInt(sv.substr(17, 2), second)) {
        return std::nullopt;
    }
    if (year < 1970 || month < 1 || month > 12 || day < 1
        || hour > 23 || minute > 59 || second > 59) {
        return std::nullopt;
    }
    static constexpr int daysInMonth[] = {31, 28, 31, 30, 31, 30,
                                          31, 31, 30, 31, 30, 31};
    int maxDay = daysInMonth[month - 1];
    const bool leap = (year % 400 == 0) || ((year % 4 == 0) && (year % 100 != 0));
    if (month == 2 && leap) maxDay = 29;
    if (day > maxDay) return std::nullopt;

    std::tm tmValue{};
    tmValue.tm_year = year - 1900;
    tmValue.tm_mon = month - 1;
    tmValue.tm_mday = day;
    tmValue.tm_hour = hour;
    tmValue.tm_min = minute;
    tmValue.tm_sec = second;
    tmValue.tm_isdst = 0;
    const std::time_t t = toTimeUtc(tmValue);
    if (t == static_cast<std::time_t>(-1)) return std::nullopt;
    return std::chrono::system_clock::from_time_t(t);
}

std::optional<LogEntry> LogQueryEngine::parseLine(const std::string& line) {
    // Expected layout: [timestamp] [LEVEL] [source] message...
    // Bracket fields are extracted by index search; nothing fancier is needed.
    std::size_t pos = 0;

    auto readBracketField = [&](std::string& out) -> bool {
        if (pos >= line.size() || line[pos] != '[') return false;
        const std::size_t end = line.find(']', pos + 1);
        if (end == std::string::npos) return false;
        out.assign(line, pos + 1, end - pos - 1);
        pos = end + 1;
        // skip a single space (or any run of spaces) between fields
        while (pos < line.size() && line[pos] == ' ') ++pos;
        return true;
    };

    std::string tsToken;
    std::string levelToken;
    std::string sourceToken;
    if (!readBracketField(tsToken)) return std::nullopt;
    if (!readBracketField(levelToken)) return std::nullopt;
    if (!readBracketField(sourceToken)) return std::nullopt;

    auto tsOpt = parseIsoTimestamp(tsToken);
    if (!tsOpt) return std::nullopt;

    LogEntry entry;
    entry.timestamp = *tsOpt;
    entry.level = parseLevelToken(levelToken);
    entry.source = std::move(sourceToken);
    entry.message = (pos < line.size()) ? line.substr(pos) : std::string{};
    return entry;
}

LogQueryEngine::LogQueryEngine(std::vector<LogEntry> entries) : entries_(std::move(entries)) {
    buildIndices();
}

LogQueryEngine LogQueryEngine::fromLines(const std::vector<std::string>& lines) {
    std::vector<LogEntry> parsed;
    parsed.reserve(lines.size());
    for (const auto& line : lines) {
        if (auto entry = parseLine(line)) {
            parsed.push_back(std::move(*entry));
        }
    }
    return LogQueryEngine(std::move(parsed));
}

void LogQueryEngine::buildIndices() {
    byTime_.clear();
    for (auto& bucket : byLevel_) bucket.clear();
    bySource_.clear();
    byTrigram_.clear();

    byTime_.resize(entries_.size());
    for (std::size_t i = 0; i < entries_.size(); ++i) byTime_[i] = i;
    std::sort(byTime_.begin(), byTime_.end(), [&](std::size_t a, std::size_t b) {
        return entries_[a].timestamp < entries_[b].timestamp;
    });

    constexpr std::size_t kTrigram = 3;
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        byLevel_[levelIndex(entries_[i].level)].push_back(i);
        bySource_[entries_[i].source].push_back(i);

        const std::string& msg = entries_[i].message;
        if (msg.size() >= kTrigram) {
            for (std::size_t pos = 0; pos + kTrigram <= msg.size(); ++pos) {
                byTrigram_[msg.substr(pos, kTrigram)].push_back(i);
            }
        }
    }

    auto dedupe = [](std::vector<std::size_t>& v) {
        std::sort(v.begin(), v.end());
        v.erase(std::unique(v.begin(), v.end()), v.end());
    };
    for (auto& v : byLevel_) dedupe(v);
    for (auto& [_, v] : bySource_) dedupe(v);
    for (auto& [_, v] : byTrigram_) dedupe(v);
}

std::vector<LogEntry> LogQueryEngine::query(const LogQuery& q) const {
    std::vector<LogEntry> result;
    if (entries_.empty()) return result;

    std::vector<std::size_t> candidates;

    if (q.timeRange) {
        const auto& range = *q.timeRange;
        const auto lo = std::lower_bound(byTime_.begin(), byTime_.end(), range.from,
            [&](std::size_t idx, const TimePoint& tp) {
                return entries_[idx].timestamp < tp;
            });
        const auto hi = std::upper_bound(byTime_.begin(), byTime_.end(), range.to,
            [&](const TimePoint& tp, std::size_t idx) {
                return tp < entries_[idx].timestamp;
            });
        candidates.assign(lo, hi);
        std::sort(candidates.begin(), candidates.end());
    } else {
        candidates.resize(entries_.size());
        for (std::size_t i = 0; i < entries_.size(); ++i) candidates[i] = i;
    }

    if (q.level) {
        candidates = intersectSorted(candidates, byLevel_[levelIndex(*q.level)]);
    }

    if (q.source) {
        const auto it = bySource_.find(*q.source);
        if (it == bySource_.end()) return result;
        candidates = intersectSorted(candidates, it->second);
    }

    if (q.messageContains && !q.messageContains->empty()) {
        const std::string& needle = *q.messageContains;
        constexpr std::size_t kTrigram = 3;
        if (needle.size() >= kTrigram) {
            std::vector<std::size_t> trigramHits;
            bool first = true;
            for (std::size_t pos = 0; pos + kTrigram <= needle.size(); ++pos) {
                const auto it = byTrigram_.find(needle.substr(pos, kTrigram));
                if (it == byTrigram_.end()) {
                    trigramHits.clear();
                    first = false;
                    break;
                }
                if (first) { trigramHits = it->second; first = false; }
                else { trigramHits = intersectSorted(trigramHits, it->second); }
            }
            candidates = intersectSorted(candidates, trigramHits);
        }
        // Final substring check: trigram pruning can produce false positives.
        std::vector<std::size_t> verified;
        verified.reserve(candidates.size());
        for (auto idx : candidates) {
            if (entries_[idx].message.find(needle) != std::string::npos) {
                verified.push_back(idx);
            }
        }
        candidates = std::move(verified);
    }

    std::sort(candidates.begin(), candidates.end(), [&](std::size_t a, std::size_t b) {
        return entries_[a].timestamp < entries_[b].timestamp;
    });

    result.reserve(candidates.size());
    for (auto idx : candidates) result.push_back(entries_[idx]);
    return result;
}

}
