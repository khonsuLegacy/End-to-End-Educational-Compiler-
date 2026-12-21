#include "history.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <utility>

#if defined(EDUC_HAVE_SQLITE)
#include <sqlite3.h>
#endif

namespace educ {
namespace {

std::string utcTimestamp() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
#if defined(_WIN32)
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    char buffer[32];
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buffer;
}

}  // namespace

History::History(std::string path, std::size_t keep)
    : path_(std::move(path)), keep_(keep == 0 ? 1 : keep) {
    if (path_.empty()) {
        enabled_ = false;
        backend_ = "disabled";
        return;
    }
    enabled_ = true;

#if defined(EDUC_HAVE_SQLITE)
    if (openDatabase()) {
        persistent_ = (path_ != ":memory:");
        backend_ = "sqlite";
        return;
    }
    // Falling back rather than failing: a read-only directory should not stop
    // the server from starting.
    backend_ = "memory";
#else
    backend_ = "memory";
#endif
    persistent_ = false;
}

History::~History() { closeDatabase(); }

#if defined(EDUC_HAVE_SQLITE)

bool History::openDatabase() {
    sqlite3* db = nullptr;
    const int rc = sqlite3_open(path_.c_str(), &db);
    if (rc != SQLITE_OK || db == nullptr) {
        lastError_ = db != nullptr ? sqlite3_errmsg(db) : "sqlite3_open failed";
        if (db != nullptr) {
            sqlite3_close(db);
        }
        return false;
    }

    static const char* kSchema =
        "CREATE TABLE IF NOT EXISTS compilations ("
        "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  timestamp TEXT NOT NULL,"
        "  source TEXT NOT NULL,"
        "  success INTEGER NOT NULL,"
        "  error_count INTEGER NOT NULL,"
        "  warning_count INTEGER NOT NULL,"
        "  stage_reached TEXT NOT NULL,"
        "  tac_instructions INTEGER NOT NULL,"
        "  optimized_instructions INTEGER NOT NULL,"
        "  total_ms REAL NOT NULL"
        ");";

    char* message = nullptr;
    if (sqlite3_exec(db, kSchema, nullptr, nullptr, &message) != SQLITE_OK) {
        lastError_ = message != nullptr ? message : "failed to create the history table";
        sqlite3_free(message);
        sqlite3_close(db);
        return false;
    }

    handle_ = db;
    return true;
}

void History::closeDatabase() {
    if (handle_ != nullptr) {
        sqlite3_close(static_cast<sqlite3*>(handle_));
        handle_ = nullptr;
    }
}

void History::record(const std::string& source, const CompileResult& result) {
    if (!enabled_) {
        return;
    }
    double total = 0.0;
    for (const auto& t : result.timings) {
        total += t.milliseconds;
    }

    std::lock_guard<std::mutex> lock(mutex_);

    if (handle_ == nullptr) {
        HistoryEntry entry;
        entry.id = nextId_++;
        entry.timestamp = utcTimestamp();
        entry.source = source;
        entry.success = result.success;
        entry.errorCount = static_cast<int>(result.diagnostics.countErrors());
        entry.warningCount = static_cast<int>(result.diagnostics.countWarnings());
        entry.stageReached = to_string(result.stageReached);
        entry.tacInstructions = static_cast<int>(result.tac.size());
        entry.optimizedInstructions = static_cast<int>(result.optimizedTac.size());
        entry.totalMilliseconds = total;
        memory_.push_back(std::move(entry));
        if (memory_.size() > keep_) {
            memory_.erase(memory_.begin(), memory_.begin() +
                                               static_cast<long>(memory_.size() - keep_));
        }
        return;
    }

    auto* db = static_cast<sqlite3*>(handle_);
    static const char* kInsert =
        "INSERT INTO compilations (timestamp, source, success, error_count, warning_count,"
        " stage_reached, tac_instructions, optimized_instructions, total_ms)"
        " VALUES (?,?,?,?,?,?,?,?,?);";

    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(db, kInsert, -1, &statement, nullptr) != SQLITE_OK) {
        lastError_ = sqlite3_errmsg(db);
        return;
    }
    const std::string timestamp = utcTimestamp();
    const std::string stage = to_string(result.stageReached);
    sqlite3_bind_text(statement, 1, timestamp.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(statement, 2, source.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(statement, 3, result.success ? 1 : 0);
    sqlite3_bind_int(statement, 4, static_cast<int>(result.diagnostics.countErrors()));
    sqlite3_bind_int(statement, 5, static_cast<int>(result.diagnostics.countWarnings()));
    sqlite3_bind_text(statement, 6, stage.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(statement, 7, static_cast<int>(result.tac.size()));
    sqlite3_bind_int(statement, 8, static_cast<int>(result.optimizedTac.size()));
    sqlite3_bind_double(statement, 9, total);

    if (sqlite3_step(statement) != SQLITE_DONE) {
        lastError_ = sqlite3_errmsg(db);
    }
    sqlite3_finalize(statement);

    // Keep the table bounded: a teaching tool has no reason to grow forever.
    const std::string trim =
        "DELETE FROM compilations WHERE id NOT IN ("
        "SELECT id FROM compilations ORDER BY id DESC LIMIT " +
        std::to_string(keep_) + ");";
    sqlite3_exec(db, trim.c_str(), nullptr, nullptr, nullptr);
}

std::vector<HistoryEntry> History::recent(std::size_t limit) const {
    std::vector<HistoryEntry> entries;
    if (!enabled_) {
        return entries;
    }
    std::lock_guard<std::mutex> lock(mutex_);

    if (handle_ == nullptr) {
        entries.assign(memory_.rbegin(), memory_.rend());
        if (entries.size() > limit) {
            entries.resize(limit);
        }
        return entries;
    }

    auto* db = static_cast<sqlite3*>(handle_);
    static const char* kSelect =
        "SELECT id, timestamp, source, success, error_count, warning_count, stage_reached,"
        " tac_instructions, optimized_instructions, total_ms"
        " FROM compilations ORDER BY id DESC LIMIT ?;";

    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(db, kSelect, -1, &statement, nullptr) != SQLITE_OK) {
        return entries;
    }
    sqlite3_bind_int(statement, 1, static_cast<int>(limit));

    while (sqlite3_step(statement) == SQLITE_ROW) {
        HistoryEntry entry;
        entry.id = sqlite3_column_int64(statement, 0);
        const auto* timestamp = sqlite3_column_text(statement, 1);
        const auto* source = sqlite3_column_text(statement, 2);
        entry.timestamp = timestamp != nullptr ? reinterpret_cast<const char*>(timestamp) : "";
        entry.source = source != nullptr ? reinterpret_cast<const char*>(source) : "";
        entry.success = sqlite3_column_int(statement, 3) != 0;
        entry.errorCount = sqlite3_column_int(statement, 4);
        entry.warningCount = sqlite3_column_int(statement, 5);
        const auto* stage = sqlite3_column_text(statement, 6);
        entry.stageReached = stage != nullptr ? reinterpret_cast<const char*>(stage) : "";
        entry.tacInstructions = sqlite3_column_int(statement, 7);
        entry.optimizedInstructions = sqlite3_column_int(statement, 8);
        entry.totalMilliseconds = sqlite3_column_double(statement, 9);
        entries.push_back(std::move(entry));
    }
    sqlite3_finalize(statement);
    return entries;
}

void History::clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    memory_.clear();
    if (handle_ != nullptr) {
        sqlite3_exec(static_cast<sqlite3*>(handle_), "DELETE FROM compilations;", nullptr, nullptr,
                     nullptr);
    }
}

#else  // ------------------------------------------------------- no SQLite

bool History::openDatabase() { return false; }
void History::closeDatabase() {}

void History::record(const std::string& source, const CompileResult& result) {
    if (!enabled_) {
        return;
    }
    double total = 0.0;
    for (const auto& t : result.timings) {
        total += t.milliseconds;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    HistoryEntry entry;
    entry.id = nextId_++;
    entry.timestamp = utcTimestamp();
    entry.source = source;
    entry.success = result.success;
    entry.errorCount = static_cast<int>(result.diagnostics.countErrors());
    entry.warningCount = static_cast<int>(result.diagnostics.countWarnings());
    entry.stageReached = to_string(result.stageReached);
    entry.tacInstructions = static_cast<int>(result.tac.size());
    entry.optimizedInstructions = static_cast<int>(result.optimizedTac.size());
    entry.totalMilliseconds = total;
    memory_.push_back(std::move(entry));
    if (memory_.size() > keep_) {
        memory_.erase(memory_.begin(),
                      memory_.begin() + static_cast<long>(memory_.size() - keep_));
    }
}

std::vector<HistoryEntry> History::recent(std::size_t limit) const {
    std::vector<HistoryEntry> entries;
    if (!enabled_) {
        return entries;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    entries.assign(memory_.rbegin(), memory_.rend());
    if (entries.size() > limit) {
        entries.resize(limit);
    }
    return entries;
}

void History::clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    memory_.clear();
}

#endif

}  // namespace educ
