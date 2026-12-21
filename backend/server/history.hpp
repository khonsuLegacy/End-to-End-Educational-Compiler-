// =============================================================================
//  history.hpp -- Optional compile history for GET /api/history.
//
//  Backed by SQLite when the project is built with EDUC_ENABLE_SQLITE (the
//  default); otherwise it keeps the last N entries in memory so the endpoint
//  still works, just without persistence. Either way the rest of the server
//  does not care which it got.
//
//  Crow serves requests from a thread pool, so every operation here is guarded
//  by a mutex.
// =============================================================================
#pragma once

#include <cstddef>
#include <mutex>
#include <string>
#include <vector>

#include "compiler/pipeline.hpp"

namespace educ {

struct HistoryEntry {
    long long id = 0;
    std::string timestamp;  // ISO-8601 UTC
    std::string source;
    bool success = false;
    int errorCount = 0;
    int warningCount = 0;
    std::string stageReached;
    int tacInstructions = 0;
    int optimizedInstructions = 0;
    double totalMilliseconds = 0.0;
};

class History {
public:
    // `path` is a SQLite file name, ":memory:" for a transient database, or an
    // empty string to disable recording entirely.
    explicit History(std::string path, std::size_t keep = 50);
    ~History();

    History(const History&) = delete;
    History& operator=(const History&) = delete;

    bool enabled() const { return enabled_; }
    bool persistent() const { return persistent_; }
    const std::string& backend() const { return backend_; }
    const std::string& lastError() const { return lastError_; }

    void record(const std::string& source, const CompileResult& result);
    std::vector<HistoryEntry> recent(std::size_t limit) const;
    void clear();

private:
    bool openDatabase();
    void closeDatabase();

    std::string path_;
    std::size_t keep_;
    bool enabled_ = false;
    bool persistent_ = false;
    std::string backend_ = "disabled";
    std::string lastError_;

    mutable std::mutex mutex_;
    std::vector<HistoryEntry> memory_;  // used when SQLite is unavailable
    long long nextId_ = 1;

    void* handle_ = nullptr;  // sqlite3*, opaque so this header needs no sqlite3.h
};

}  // namespace educ
