// =============================================================================
//  educ_server -- the Crow REST API entry point.
//
//  Everything interesting lives in routes.cpp; this file only parses the
//  command line, builds the app and runs it.
// =============================================================================
#include <crow.h>

#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>

#include "history.hpp"
#include "routes.hpp"

namespace {

void printUsage() {
    std::cout << R"(educ_server -- REST API for the EduLang educational compiler

Usage:
  educ_server [options]

Options:
  --port N            listen on this port (default 8080)
  --bind ADDRESS      bind address (default 0.0.0.0)
  --frontend DIR      directory holding the built frontend (default: frontend/dist)
  --history PATH      SQLite file for the compile history
                      (":memory:" for transient, "" to disable)
  --history-limit N   how many compilations to keep (default 50)
  --max-body N        maximum request body in bytes (default 102400)
  --threads N         server concurrency (default 2)
  -v, --verbose       verbose request logging
  -h, --help          this message

Endpoints: /api/health /api/compile /api/tokens /api/parse /api/analyze
           /api/examples /api/history  and the built frontend at /
)";
}

}  // namespace

int main(int argc, char** argv) {
    educ::ServerConfig config;
#if defined(EDUC_FRONTEND_DIR)
    config.frontendDir = EDUC_FRONTEND_DIR;
#endif

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto next = [&](const char* what) -> std::string {
            if (i + 1 >= argc) {
                std::cerr << "educ_server: " << what << " needs a value\n";
                std::exit(2);
            }
            return argv[++i];
        };

        if (arg == "-h" || arg == "--help") {
            printUsage();
            return 0;
        } else if (arg == "--port") {
            config.port = static_cast<std::uint16_t>(std::stoi(next("--port")));
        } else if (arg == "--bind") {
            config.bindAddress = next("--bind");
        } else if (arg == "--frontend") {
            config.frontendDir = next("--frontend");
        } else if (arg == "--history") {
            config.historyPath = next("--history");
        } else if (arg == "--history-limit") {
            config.historyLimit = static_cast<std::size_t>(std::stoul(next("--history-limit")));
        } else if (arg == "--max-body") {
            config.maxBodyBytes = static_cast<std::size_t>(std::stoul(next("--max-body")));
        } else if (arg == "--threads") {
            config.concurrency = static_cast<unsigned>(std::stoul(next("--threads")));
        } else if (arg == "-v" || arg == "--verbose") {
            config.verbose = true;
        } else {
            std::cerr << "educ_server: unknown option '" << arg << "'\n";
            printUsage();
            return 2;
        }
    }

    try {
        educ::History history(config.historyPath, config.historyLimit);
        if (history.enabled() && !history.lastError().empty()) {
            std::cerr << "educ_server: history warning: " << history.lastError() << "\n";
        }

        educ::EducApp app;
        educ::configure_routes(app, config, history);

        crow::logger::setLogLevel(config.verbose ? crow::LogLevel::Info : crow::LogLevel::Warning);

        std::cout << "educ_server " << educ::server_version() << " listening on http://"
                  << config.bindAddress << ":" << config.port << "\n"
                  << "  history : " << history.backend() << "\n"
                  << "  frontend: "
                  << (config.frontendDir.empty() ? std::string("(none)") : config.frontendDir)
                  << "\n";

        app.bindaddr(config.bindAddress)
            .port(config.port)
            .concurrency(config.concurrency < 1 ? 1 : config.concurrency)
            .run();
    } catch (const std::exception& e) {
        std::cerr << "educ_server: fatal: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
