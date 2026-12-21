// =============================================================================
//  routes.hpp -- The Crow application: routes, CORS and static file serving.
//
//  Declaring the app separately from main() is what lets the integration test
//  start a real server on a free port in a background thread and talk to it
//  over a real socket, rather than testing the handlers in isolation.
// =============================================================================
#pragma once

#include <crow.h>

#include <cstdint>
#include <string>

#include "history.hpp"

namespace educ {

// Permissive CORS, so the Vite dev server on :5173 can call the API on :8080.
// A preflight OPTIONS request is answered here and never reaches a route.
struct CorsMiddleware {
    struct context {};

    void before_handle(crow::request& request, crow::response& response, context& ctx);
    void after_handle(crow::request& request, crow::response& response, context& ctx);
};

using EducApp = crow::App<CorsMiddleware>;

struct ServerConfig {
    std::string bindAddress = "0.0.0.0";
    std::uint16_t port = 8080;

    // Directory holding the built frontend. Served at / when it exists.
    std::string frontendDir;

    // SQLite file for the compile history; ":memory:" for a transient one and
    // "" to disable the feature.
    std::string historyPath = "educ-history.db";
    std::size_t historyLimit = 50;

    std::size_t maxBodyBytes = 100 * 1024;  // 100 KB, as specified
    unsigned concurrency = 2;
    bool verbose = false;
};

// Registers every route on `app`. `history` must outlive `app`.
void configure_routes(EducApp& app, const ServerConfig& config, History& history);

// The version reported by /api/health.
const char* server_version();

}  // namespace educ
