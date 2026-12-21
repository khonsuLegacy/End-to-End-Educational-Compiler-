#include "routes.hpp"

#include <fstream>
#include <sstream>
#include <string>
#include <utility>

#include "compiler/examples.hpp"
#include "compiler/irgen.hpp"
#include "compiler/lexer.hpp"
#include "compiler/parser.hpp"
#include "compiler/pipeline.hpp"
#include "compiler/semantic.hpp"
#include "compiler/serialize.hpp"

namespace educ {

const char* server_version() { return "1.0.0"; }

// -----------------------------------------------------------------------------
//  CORS
// -----------------------------------------------------------------------------

void CorsMiddleware::before_handle(crow::request& request, crow::response& response, context&) {
    // Crow runs middleware before routing, so answering the preflight here means
    // no OPTIONS route has to exist for every endpoint.
    if (request.method == crow::HTTPMethod::Options) {
        response.code = 204;
        response.add_header("Access-Control-Allow-Origin", "*");
        response.add_header("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
        response.add_header("Access-Control-Allow-Headers", "Content-Type");
        response.add_header("Access-Control-Max-Age", "86400");
        response.end();
    }
}

void CorsMiddleware::after_handle(crow::request&, crow::response& response, context&) {
    response.add_header("Access-Control-Allow-Origin", "*");
    response.add_header("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
    response.add_header("Access-Control-Allow-Headers", "Content-Type");
}

namespace {

crow::response jsonResponse(int code, const json& body) {
    crow::response response(code, body.dump());
    response.set_header("Content-Type", "application/json");
    return response;
}

crow::response errorResponse(int code, const std::string& message, const std::string& hint = {}) {
    json body{{"success", false}, {"error", message}};
    if (!hint.empty()) {
        body["hint"] = hint;
    }
    return jsonResponse(code, body);
}

// The outcome of validating a request body: either a usable source string or a
// ready-made error response. crow::response is move-only, so callers return it
// with std::move.
struct ParsedRequest {
    bool ok = false;
    std::string source;
    json options = json::object();
    crow::response error = crow::response(400);
};

ParsedRequest parseRequest(const crow::request& request, std::size_t maxBodyBytes) {
    ParsedRequest parsed;

    if (request.body.size() > maxBodyBytes) {
        parsed.error = errorResponse(
            413,
            "Request body is too large (" + std::to_string(request.body.size()) +
                " bytes, limit " + std::to_string(maxBodyBytes) + ")",
            "EduLang programs are small; split the input or raise --max-body.");
        return parsed;
    }
    if (request.body.empty()) {
        parsed.error = errorResponse(400, "Request body is empty",
                                     "Send a JSON object such as {\"source\": \"print(1);\"}.");
        return parsed;
    }

    json body;
    try {
        body = json::parse(request.body);
    } catch (const json::parse_error& e) {
        parsed.error = errorResponse(400, std::string("Malformed JSON: ") + e.what(),
                                     "The body must be a JSON object with a \"source\" field.");
        return parsed;
    }

    if (!body.is_object()) {
        parsed.error = errorResponse(400, "Request body must be a JSON object",
                                     "Send {\"source\": \"...\"}.");
        return parsed;
    }
    if (!body.contains("source") || !body["source"].is_string()) {
        parsed.error = errorResponse(400, "Missing required field \"source\" (a string)",
                                     "Send {\"source\": \"print(1);\"}.");
        return parsed;
    }

    parsed.source = body["source"].get<std::string>();
    if (parsed.source.find_first_not_of(" \t\r\n") == std::string::npos) {
        parsed.error = errorResponse(400, "Source is empty",
                                     "Type a program, or load one from /api/examples.");
        return parsed;
    }
    if (parsed.source.size() > maxBodyBytes) {
        parsed.error =
            errorResponse(413, "Source is too large (" + std::to_string(parsed.source.size()) +
                                   " bytes, limit " + std::to_string(maxBodyBytes) + ")");
        return parsed;
    }

    if (body.contains("options") && body["options"].is_object()) {
        parsed.options = body["options"];
    }
    parsed.ok = true;
    return parsed;
}

// --- static file serving -----------------------------------------------------

std::string mimeTypeFor(const std::string& path) {
    const auto dot = path.find_last_of('.');
    const std::string extension = dot == std::string::npos ? "" : path.substr(dot);
    if (extension == ".html") return "text/html; charset=utf-8";
    if (extension == ".js" || extension == ".mjs") return "application/javascript; charset=utf-8";
    if (extension == ".css") return "text/css; charset=utf-8";
    if (extension == ".json" || extension == ".map") return "application/json; charset=utf-8";
    if (extension == ".svg") return "image/svg+xml";
    if (extension == ".png") return "image/png";
    if (extension == ".jpg" || extension == ".jpeg") return "image/jpeg";
    if (extension == ".ico") return "image/x-icon";
    if (extension == ".woff") return "font/woff";
    if (extension == ".woff2") return "font/woff2";
    if (extension == ".txt") return "text/plain; charset=utf-8";
    return "application/octet-stream";
}

// Rejects anything that could escape the frontend directory. The server is
// meant for localhost, but a path-traversal hole is never acceptable.
bool isSafeRelativePath(const std::string& path) {
    if (path.empty()) {
        return false;
    }
    if (path.front() == '/' || path.front() == '\\') {
        return false;
    }
    if (path.find("..") != std::string::npos) {
        return false;
    }
    if (path.find(':') != std::string::npos) {  // Windows drive letters
        return false;
    }
    for (const char c : path) {
        if (static_cast<unsigned char>(c) < 0x20) {
            return false;
        }
    }
    return true;
}

bool readFile(const std::string& path, std::string& contents) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return false;
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    contents = buffer.str();
    return true;
}

crow::response serveFile(const std::string& directory, const std::string& relative) {
    if (directory.empty()) {
        return errorResponse(404, "The frontend has not been built",
                             "Run 'npm install && npm run build' in frontend/, or use the Vite "
                             "dev server on port 5173.");
    }
    if (!isSafeRelativePath(relative)) {
        return errorResponse(400, "Invalid path");
    }
    std::string contents;
    const std::string path = directory + "/" + relative;
    if (!readFile(path, contents)) {
        return errorResponse(404, "Not found: " + relative);
    }
    crow::response response(200, std::move(contents));
    response.set_header("Content-Type", mimeTypeFor(relative));
    return response;
}

bool frontendAvailable(const std::string& directory) {
    if (directory.empty()) {
        return false;
    }
    std::ifstream file(directory + "/index.html", std::ios::binary);
    return static_cast<bool>(file);
}

json historyToJson(const std::vector<HistoryEntry>& entries) {
    json array = json::array();
    for (const auto& e : entries) {
        array.push_back(json{
            {"id", e.id},
            {"timestamp", e.timestamp},
            {"source", e.source},
            {"success", e.success},
            {"errorCount", e.errorCount},
            {"warningCount", e.warningCount},
            {"stageReached", e.stageReached},
            {"tacInstructions", e.tacInstructions},
            {"optimizedInstructions", e.optimizedInstructions},
            {"totalMilliseconds", e.totalMilliseconds},
        });
    }
    return array;
}

}  // namespace

// -----------------------------------------------------------------------------
//  Routes
// -----------------------------------------------------------------------------

void configure_routes(EducApp& app, const ServerConfig& config, History& history) {
    const std::string frontendDir = config.frontendDir;
    const std::size_t maxBody = config.maxBodyBytes;
    const std::size_t historyLimit = config.historyLimit;
    History* historyPtr = &history;

    // --- GET /api/health ---------------------------------------------------
    CROW_ROUTE(app, "/api/health").methods(crow::HTTPMethod::Get)([frontendDir, historyPtr]() {
        return jsonResponse(200, json{
                                     {"status", "ok"},
                                     {"version", server_version()},
                                     {"language", "EduLang"},
                                     {"features",
                                      json{
                                          {"history", historyPtr->enabled()},
                                          {"historyBackend", historyPtr->backend()},
                                          {"frontend", frontendAvailable(frontendDir)},
                                      }},
                                 });
    });

    // --- POST /api/compile -------------------------------------------------
    CROW_ROUTE(app, "/api/compile")
        .methods(crow::HTTPMethod::Post)([maxBody, historyPtr](const crow::request& request) {
            ParsedRequest parsed = parseRequest(request, maxBody);
            if (!parsed.ok) {
                return std::move(parsed.error);
            }
            try {
                CompileOptions options = options_from_json(parsed.options);
                options.maxSourceBytes = maxBody;
                const CompileResult result = compile(parsed.source, options);
                historyPtr->record(parsed.source, result);
                // Note the status code: a program with errors is a SUCCESSFUL
                // request about an unsuccessful compilation, so it is 200 with
                // success:false. 4xx is reserved for a malformed request.
                return jsonResponse(200, to_json(result));
            } catch (const std::exception& e) {
                return errorResponse(500, std::string("Internal compiler error: ") + e.what(),
                                     "This is a bug in the compiler, not in your program.");
            }
        });

    // --- POST /api/tokens (lexer only) -------------------------------------
    CROW_ROUTE(app, "/api/tokens")
        .methods(crow::HTTPMethod::Post)([maxBody](const crow::request& request) {
            ParsedRequest parsed = parseRequest(request, maxBody);
            if (!parsed.ok) {
                return std::move(parsed.error);
            }
            try {
                Diagnostics diagnostics;
                Lexer lexer(parsed.source, diagnostics);
                const TokenList tokens = lexer.tokenize();
                diagnostics.sortByLocation();
                return jsonResponse(200, json{
                                             {"success", !diagnostics.hasErrors()},
                                             {"stageReached", "lexing"},
                                             {"tokens", to_json(tokens)},
                                             {"diagnostics", to_json(diagnostics)},
                                         });
            } catch (const std::exception& e) {
                return errorResponse(500, std::string("Internal compiler error: ") + e.what());
            }
        });

    // --- POST /api/parse (lexer + parser) ----------------------------------
    CROW_ROUTE(app, "/api/parse")
        .methods(crow::HTTPMethod::Post)([maxBody](const crow::request& request) {
            ParsedRequest parsed = parseRequest(request, maxBody);
            if (!parsed.ok) {
                return std::move(parsed.error);
            }
            try {
                Diagnostics diagnostics;
                Lexer lexer(parsed.source, diagnostics);
                const TokenList tokens = lexer.tokenize();

                json body{{"tokens", to_json(tokens)}, {"stageReached", "lexing"}};
                if (!diagnostics.hasErrorsOfKind(ErrorKind::Lexical)) {
                    Parser parser(tokens, diagnostics);
                    const ProgramPtr program = parser.parse();
                    body["ast"] = program ? ast_to_json(*program) : json(nullptr);
                    body["stageReached"] = "parsing";
                } else {
                    body["ast"] = nullptr;
                }
                diagnostics.sortByLocation();
                body["success"] = !diagnostics.hasErrors();
                body["diagnostics"] = to_json(diagnostics);
                return jsonResponse(200, body);
            } catch (const std::exception& e) {
                return errorResponse(500, std::string("Internal compiler error: ") + e.what());
            }
        });

    // --- POST /api/analyze (through semantic analysis) ---------------------
    CROW_ROUTE(app, "/api/analyze")
        .methods(crow::HTTPMethod::Post)([maxBody](const crow::request& request) {
            ParsedRequest parsed = parseRequest(request, maxBody);
            if (!parsed.ok) {
                return std::move(parsed.error);
            }
            try {
                Diagnostics diagnostics;
                Lexer lexer(parsed.source, diagnostics);
                const TokenList tokens = lexer.tokenize();

                json body{{"tokens", to_json(tokens)}, {"stageReached", "lexing"}};
                body["ast"] = nullptr;
                body["symbolTable"] = nullptr;

                if (!diagnostics.hasErrorsOfKind(ErrorKind::Lexical)) {
                    Parser parser(tokens, diagnostics);
                    ProgramPtr program = parser.parse();
                    body["ast"] = program ? ast_to_json(*program) : json(nullptr);
                    body["stageReached"] = "parsing";

                    if (!diagnostics.hasErrorsOfKind(ErrorKind::Syntax) && program) {
                        SemanticAnalyzer analyzer(diagnostics);
                        analyzer.analyze(*program);
                        // Re-serialize: analysis annotates the tree with types.
                        body["ast"] = ast_to_json(*program);
                        body["symbolTable"] = to_json(analyzer.symbolTable());
                        body["stageReached"] = "semantic";
                    }
                }
                diagnostics.sortByLocation();
                body["success"] = !diagnostics.hasErrors();
                body["diagnostics"] = to_json(diagnostics);
                return jsonResponse(200, body);
            } catch (const std::exception& e) {
                return errorResponse(500, std::string("Internal compiler error: ") + e.what());
            }
        });

    // --- GET /api/examples -------------------------------------------------
    CROW_ROUTE(app, "/api/examples").methods(crow::HTTPMethod::Get)([]() {
        return jsonResponse(200, examples_to_json());
    });

    // --- GET /api/history --------------------------------------------------
    CROW_ROUTE(app, "/api/history")
        .methods(crow::HTTPMethod::Get)([historyPtr, historyLimit](const crow::request& request) {
            std::size_t limit = historyLimit;
            if (const char* raw = request.url_params.get("limit")) {
                try {
                    const long parsed = std::stol(raw);
                    if (parsed > 0) {
                        limit = static_cast<std::size_t>(parsed);
                    }
                } catch (const std::exception&) {
                    return errorResponse(400, "The 'limit' parameter must be a positive integer");
                }
            }
            if (limit > 500) {
                limit = 500;
            }
            return jsonResponse(200, json{
                                         {"enabled", historyPtr->enabled()},
                                         {"backend", historyPtr->backend()},
                                         {"persistent", historyPtr->persistent()},
                                         {"entries", historyToJson(historyPtr->recent(limit))},
                                     });
        });

    // --- static frontend ---------------------------------------------------
    CROW_ROUTE(app, "/").methods(crow::HTTPMethod::Get)([frontendDir]() {
        return serveFile(frontendDir, "index.html");
    });

    CROW_ROUTE(app, "/<path>")
        .methods(crow::HTTPMethod::Get)([frontendDir](const std::string& path) {
            // Anything under /api that reached here is a genuine 404, not a
            // missing asset -- answering it as JSON keeps the GUI's error
            // handling simple.
            if (path.rfind("api/", 0) == 0 || path == "api") {
                return errorResponse(404, "No such API endpoint: /" + path,
                                     "See docs/api.md for the available routes.");
            }
            return serveFile(frontendDir, path);
        });
}

}  // namespace educ
