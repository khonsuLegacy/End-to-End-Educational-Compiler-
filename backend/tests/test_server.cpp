// Integration tests for the REST API.
//
// These start the REAL Crow server on a loopback port in a background thread
// and talk to it over a real TCP socket, so routing, the CORS middleware, JSON
// parsing and the status codes are all exercised end to end rather than
// stubbed.
#include <gtest/gtest.h>

#include <asio.hpp>

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "history.hpp"
#include "routes.hpp"

using json = nlohmann::json;

namespace {

// -----------------------------------------------------------------------------
//  A very small blocking HTTP/1.1 client
// -----------------------------------------------------------------------------
struct HttpResponse {
    int status = 0;
    std::string body;
    std::string headers;

    bool hasHeader(const std::string& name) const {
        return headers.find(name) != std::string::npos;
    }

    json asJson() const { return json::parse(body); }
};

std::uint16_t g_port = 0;

// Asks the operating system for a free loopback port by binding one and
// immediately releasing it. Picking from a hard-coded range instead means two
// concurrent test processes can land on the same port -- and because the
// loser's health check then reaches the WINNER's server, it wrongly concludes
// it started successfully and runs its assertions against a server that is
// about to shut down. That produced genuinely flaky failures.
std::uint16_t findFreePort() {
    try {
        asio::io_context io;
        asio::ip::tcp::acceptor acceptor(io);
        acceptor.open(asio::ip::tcp::v4());
        acceptor.bind(asio::ip::tcp::endpoint(asio::ip::make_address("127.0.0.1"), 0));
        const std::uint16_t port = acceptor.local_endpoint().port();
        acceptor.close();
        return port;
    } catch (const std::exception&) {
        return 0;
    }
}

HttpResponse httpRequest(const std::string& method, const std::string& path,
                         const std::string& body = {},
                         const std::string& contentType = "application/json") {
    HttpResponse response;
    try {
        asio::io_context io;
        asio::ip::tcp::socket socket(io);
        socket.connect(asio::ip::tcp::endpoint(asio::ip::make_address("127.0.0.1"), g_port));

        std::ostringstream request;
        request << method << " " << path << " HTTP/1.1\r\n"
                << "Host: 127.0.0.1:" << g_port << "\r\n"
                << "Connection: close\r\n";
        if (!body.empty()) {
            request << "Content-Type: " << contentType << "\r\n"
                    << "Content-Length: " << body.size() << "\r\n";
        }
        request << "\r\n" << body;

        const std::string text = request.str();
        asio::write(socket, asio::buffer(text));

        asio::error_code error;
        std::string raw;
        char buffer[4096];
        for (;;) {
            const std::size_t n = socket.read_some(asio::buffer(buffer), error);
            if (n > 0) {
                raw.append(buffer, n);
            }
            if (error) {
                break;  // eof or closed by the server
            }
        }

        const std::size_t headerEnd = raw.find("\r\n\r\n");
        if (headerEnd == std::string::npos) {
            return response;
        }
        response.headers = raw.substr(0, headerEnd);
        response.body = raw.substr(headerEnd + 4);

        const std::size_t statusStart = response.headers.find(' ');
        if (statusStart != std::string::npos) {
            response.status = std::stoi(response.headers.substr(statusStart + 1, 3));
        }
    } catch (const std::exception&) {
        response.status = 0;
    }
    return response;
}

HttpResponse postJson(const std::string& path, const json& body) {
    return httpRequest("POST", path, body.dump());
}

// -----------------------------------------------------------------------------
//  Server lifetime -- started once for the whole binary
// -----------------------------------------------------------------------------
class ServerEnvironment : public ::testing::Environment {
public:
    void SetUp() override {
        config_.bindAddress = "127.0.0.1";
        config_.historyPath = ":memory:";  // never touch the developer's disk
        config_.historyLimit = 10;
        config_.frontendDir.clear();       // exercise the "not built yet" path

        // Try a few OS-assigned ports so a busy machine does not fail the suite.
        for (int attemptNumber = 0; attemptNumber < 8; ++attemptNumber) {
            const std::uint16_t port = findFreePort();
            if (port == 0) {
                continue;
            }
            config_.port = port;
            history_ = std::make_unique<educ::History>(config_.historyPath, config_.historyLimit);
            app_ = std::make_unique<educ::EducApp>();
            educ::configure_routes(*app_, config_, *history_);
            crow::logger::setLogLevel(crow::LogLevel::Critical);

            try {
                future_ = app_->bindaddr(config_.bindAddress)
                              .port(config_.port)
                              .concurrency(2)
                              .run_async();
                app_->wait_for_server_start();
            } catch (const std::exception&) {
                app_.reset();
                history_.reset();
                continue;
            }

            g_port = config_.port;
            // Confirm it really answers before declaring success.
            for (int attempt = 0; attempt < 50; ++attempt) {
                if (httpRequest("GET", "/api/health").status == 200) {
                    started_ = true;
                    return;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(40));
            }

            app_->stop();
            if (future_.valid()) {
                future_.wait();
            }
            app_.reset();
            history_.reset();
        }
    }

    void TearDown() override {
        if (app_) {
            app_->stop();
        }
        if (future_.valid()) {
            future_.wait();
        }
        app_.reset();
        history_.reset();
    }

    static bool started() { return started_; }

private:
    educ::ServerConfig config_;
    std::unique_ptr<educ::History> history_;
    std::unique_ptr<educ::EducApp> app_;
    std::future<void> future_;
    static bool started_;
};

bool ServerEnvironment::started_ = false;

// Every test is skipped (not failed) if the server could not be started, so a
// sandbox without loopback networking does not produce false failures.
#define REQUIRE_SERVER()                                            \
    do {                                                            \
        if (!ServerEnvironment::started()) {                        \
            GTEST_SKIP() << "could not start a local HTTP server";  \
        }                                                           \
    } while (false)

}  // namespace

// =============================================================================
//  Health and examples
// =============================================================================

TEST(Api, Health) {
    REQUIRE_SERVER();
    const HttpResponse r = httpRequest("GET", "/api/health");
    ASSERT_EQ(r.status, 200);
    const json body = r.asJson();
    EXPECT_EQ(body["status"].get<std::string>(), "ok");
    EXPECT_FALSE(body["version"].get<std::string>().empty());
    EXPECT_TRUE(body.contains("features"));
}

TEST(Api, CorsHeadersArePresent) {
    REQUIRE_SERVER();
    const HttpResponse r = httpRequest("GET", "/api/health");
    ASSERT_EQ(r.status, 200);
    EXPECT_TRUE(r.hasHeader("Access-Control-Allow-Origin"));
}

TEST(Api, PreflightIsAnswered) {
    REQUIRE_SERVER();
    const HttpResponse r = httpRequest("OPTIONS", "/api/compile");
    EXPECT_EQ(r.status, 204);
    EXPECT_TRUE(r.hasHeader("Access-Control-Allow-Methods"));
}

TEST(Api, Examples) {
    REQUIRE_SERVER();
    const HttpResponse r = httpRequest("GET", "/api/examples");
    ASSERT_EQ(r.status, 200);
    const json body = r.asJson();
    ASSERT_TRUE(body.is_array());
    EXPECT_GE(body.size(), 15u);
    EXPECT_TRUE(body[0].contains("id"));
    EXPECT_TRUE(body[0].contains("title"));
    EXPECT_TRUE(body[0].contains("source"));
}

// =============================================================================
//  /api/compile
// =============================================================================

TEST(Api, CompileValidProgram) {
    REQUIRE_SERVER();
    const HttpResponse r = postJson("/api/compile", json{{"source", "int a = 1; print(a + 1);"}});
    ASSERT_EQ(r.status, 200);
    const json body = r.asJson();
    EXPECT_TRUE(body["success"].get<bool>()) << body["diagnostics"].dump();
    EXPECT_EQ(body["stageReached"].get<std::string>(), "complete");
    EXPECT_FALSE(body["tokens"].empty());
    EXPECT_FALSE(body["tac"].empty());
    EXPECT_FALSE(body["targetCode"]["instructions"].empty());
}

// A program with errors is a successful REQUEST about a failed COMPILATION.
TEST(Api, CompileErrorsAreTwoHundredWithSuccessFalse) {
    REQUIRE_SERVER();
    const HttpResponse r = postJson("/api/compile", json{{"source", "print(ghost);"}});
    ASSERT_EQ(r.status, 200);
    const json body = r.asJson();
    EXPECT_FALSE(body["success"].get<bool>());
    ASSERT_FALSE(body["diagnostics"].empty());
    EXPECT_EQ(body["diagnostics"][0]["kind"].get<std::string>(), "semantic");
    EXPECT_FALSE(body["diagnostics"][0]["hint"].get<std::string>().empty());
}

TEST(Api, CompileWithOptions) {
    REQUIRE_SERVER();
    const HttpResponse r = postJson(
        "/api/compile", json{{"source", "int a; a = 2 * 3; print(a);"},
                             {"options", {{"optimize", true}, {"runProgram", true},
                                          {"registers", 2}}}});
    ASSERT_EQ(r.status, 200);
    const json body = r.asJson();
    ASSERT_TRUE(body["success"].get<bool>()) << body["diagnostics"].dump();
    ASSERT_TRUE(body["executed"].get<bool>());
    EXPECT_EQ(body["execution"]["output"][0].get<std::string>(), "6");
    EXPECT_LE(body["targetCode"]["registersUsed"].get<int>(), 2);
}

TEST(Api, CompileWithSelectedPasses) {
    REQUIRE_SERVER();
    const HttpResponse r = postJson(
        "/api/compile",
        json{{"source", "int x = 3; int r; r = x * 1; int f; f = 2 * 3; print(r + f);"},
             {"options", {{"passes", json::array({"folding"})}}}});
    ASSERT_EQ(r.status, 200);
    const json body = r.asJson();
    ASSERT_TRUE(body["success"].get<bool>());
    for (const auto& change : body["optimizationLog"]) {
        EXPECT_EQ(change["pass"].get<std::string>(), "constant-folding");
    }
}

// =============================================================================
//  Phase-specific endpoints
// =============================================================================

TEST(Api, TokensEndpoint) {
    REQUIRE_SERVER();
    const HttpResponse r = postJson("/api/tokens", json{{"source", "int a = 1;"}});
    ASSERT_EQ(r.status, 200);
    const json body = r.asJson();
    EXPECT_TRUE(body["success"].get<bool>());
    EXPECT_GE(body["tokens"].size(), 5u);
    EXPECT_FALSE(body.contains("ast")) << "the tokens endpoint stops after lexing";
}

TEST(Api, ParseEndpoint) {
    REQUIRE_SERVER();
    const HttpResponse r = postJson("/api/parse", json{{"source", "int a = 1 + 2;"}});
    ASSERT_EQ(r.status, 200);
    const json body = r.asJson();
    EXPECT_TRUE(body["success"].get<bool>());
    EXPECT_FALSE(body["tokens"].empty());
    ASSERT_TRUE(body["ast"].is_object());
    EXPECT_EQ(body["ast"]["kind"].get<std::string>(), "Program");
    EXPECT_FALSE(body.contains("symbolTable"));
}

TEST(Api, ParseEndpointReturnsNullAstOnLexicalError) {
    REQUIRE_SERVER();
    const HttpResponse r = postJson("/api/parse", json{{"source", "int a = @;"}});
    ASSERT_EQ(r.status, 200);
    const json body = r.asJson();
    EXPECT_FALSE(body["success"].get<bool>());
    EXPECT_TRUE(body["ast"].is_null());
    EXPECT_FALSE(body["tokens"].empty());
}

TEST(Api, AnalyzeEndpoint) {
    REQUIRE_SERVER();
    const HttpResponse r =
        postJson("/api/analyze", json{{"source", "int a = 1; { int b = 2; print(b); } print(a);"}});
    ASSERT_EQ(r.status, 200);
    const json body = r.asJson();
    EXPECT_TRUE(body["success"].get<bool>()) << body["diagnostics"].dump();
    EXPECT_EQ(body["stageReached"].get<std::string>(), "semantic");
    ASSERT_TRUE(body["symbolTable"].is_object());
    EXPECT_GE(body["symbolTable"]["symbols"].size(), 2u);
    EXPECT_FALSE(body.contains("tac")) << "the analyze endpoint stops before IR generation";
}

TEST(Api, AnalyzeEndpointReportsSemanticErrors) {
    REQUIRE_SERVER();
    const HttpResponse r = postJson("/api/analyze", json{{"source", "int a = 1.5;"}});
    ASSERT_EQ(r.status, 200);
    const json body = r.asJson();
    EXPECT_FALSE(body["success"].get<bool>());
    EXPECT_EQ(body["diagnostics"][0]["kind"].get<std::string>(), "semantic");
}

// =============================================================================
//  Bad requests
// =============================================================================

TEST(Api, MalformedJsonIsFourHundred) {
    REQUIRE_SERVER();
    const HttpResponse r = httpRequest("POST", "/api/compile", "{not json at all");
    EXPECT_EQ(r.status, 400);
    const json body = r.asJson();
    EXPECT_FALSE(body["success"].get<bool>());
    EXPECT_NE(body["error"].get<std::string>().find("Malformed JSON"), std::string::npos);
}

TEST(Api, EmptyBodyIsFourHundred) {
    REQUIRE_SERVER();
    const HttpResponse r = httpRequest("POST", "/api/compile", "");
    EXPECT_EQ(r.status, 400);
}

TEST(Api, MissingSourceFieldIsFourHundred) {
    REQUIRE_SERVER();
    const HttpResponse r = postJson("/api/compile", json{{"program", "print(1);"}});
    EXPECT_EQ(r.status, 400);
    EXPECT_NE(r.asJson()["error"].get<std::string>().find("source"), std::string::npos);
}

TEST(Api, NonStringSourceIsFourHundred) {
    REQUIRE_SERVER();
    const HttpResponse r = postJson("/api/compile", json{{"source", 42}});
    EXPECT_EQ(r.status, 400);
}

TEST(Api, BodyThatIsNotAnObjectIsFourHundred) {
    REQUIRE_SERVER();
    const HttpResponse r = httpRequest("POST", "/api/compile", "[1,2,3]");
    EXPECT_EQ(r.status, 400);
}

TEST(Api, EmptySourceIsFourHundred) {
    REQUIRE_SERVER();
    EXPECT_EQ(postJson("/api/compile", json{{"source", ""}}).status, 400);
    EXPECT_EQ(postJson("/api/compile", json{{"source", "   \n\t "}}).status, 400);
}

TEST(Api, OversizedSourceIsFourThirteen) {
    REQUIRE_SERVER();
    const std::string huge(200000, 'a');
    const HttpResponse r = postJson("/api/compile", json{{"source", huge}});
    EXPECT_EQ(r.status, 413);
}

TEST(Api, UnknownApiRouteIsFourOhFourJson) {
    REQUIRE_SERVER();
    const HttpResponse r = httpRequest("GET", "/api/nope");
    EXPECT_EQ(r.status, 404);
    EXPECT_NO_THROW(r.asJson());
}

TEST(Api, GarbageInputDoesNotCrashTheServer) {
    REQUIRE_SERVER();
    const char* payloads[] = {
        R"({"source": "@#$%^&*"})",
        R"({"source": "}}}}}}}}"})",
        R"({"source": "while (true) print(1);"})",
        R"({"source": "((((((((((("})",
        R"({"source": "int a = 1;", "options": "not an object"})",
        R"({"source": "print(1);", "options": {"registers": -5}})",
        R"({"source": "print(1);", "options": {"passes": ["nonsense"]}})",
    };
    for (const char* payload : payloads) {
        const HttpResponse r = httpRequest("POST", "/api/compile", payload);
        EXPECT_TRUE(r.status == 200 || r.status == 400) << payload << " -> " << r.status;
    }
    // Still alive afterwards.
    EXPECT_EQ(httpRequest("GET", "/api/health").status, 200);
}

// =============================================================================
//  History
// =============================================================================

TEST(Api, HistoryRecordsCompilations) {
    REQUIRE_SERVER();
    postJson("/api/compile", json{{"source", "int historyProbe = 1; print(historyProbe);"}});

    const HttpResponse r = httpRequest("GET", "/api/history?limit=10");
    ASSERT_EQ(r.status, 200);
    const json body = r.asJson();
    EXPECT_TRUE(body["enabled"].get<bool>());
    ASSERT_TRUE(body["entries"].is_array());
    ASSERT_FALSE(body["entries"].empty());

    bool found = false;
    for (const auto& entry : body["entries"]) {
        if (entry["source"].get<std::string>().find("historyProbe") != std::string::npos) {
            found = true;
            EXPECT_TRUE(entry.contains("timestamp"));
            EXPECT_TRUE(entry.contains("success"));
            EXPECT_TRUE(entry.contains("stageReached"));
        }
    }
    EXPECT_TRUE(found);
}

TEST(Api, HistoryRejectsABadLimit) {
    REQUIRE_SERVER();
    EXPECT_EQ(httpRequest("GET", "/api/history?limit=abc").status, 400);
}

// =============================================================================
//  Static frontend
// =============================================================================

TEST(Api, RootExplainsItselfWhenTheFrontendIsNotBuilt) {
    REQUIRE_SERVER();
    const HttpResponse r = httpRequest("GET", "/");
    EXPECT_EQ(r.status, 404);
    const json body = r.asJson();
    EXPECT_NE(body["error"].get<std::string>().find("frontend"), std::string::npos);
    EXPECT_TRUE(body.contains("hint"));
}

TEST(Api, PathTraversalIsRefused) {
    REQUIRE_SERVER();
    for (const char* path : {"/../CMakeLists.txt", "/..%2fCMakeLists.txt", "/a/../../etc/passwd"}) {
        const HttpResponse r = httpRequest("GET", path);
        EXPECT_NE(r.status, 200) << path;
    }
}

// =============================================================================
//  Concurrency
// =============================================================================

TEST(Api, HandlesConcurrentRequests) {
    REQUIRE_SERVER();
    std::vector<std::thread> threads;
    std::atomic<int> succeeded{0};
    for (int i = 0; i < 8; ++i) {
        threads.emplace_back([&succeeded, i]() {
            const HttpResponse r = postJson(
                "/api/compile",
                json{{"source", "int a = " + std::to_string(i) + "; print(a);"},
                     {"options", {{"runProgram", true}}}});
            if (r.status == 200 && r.asJson()["success"].get<bool>()) {
                ++succeeded;
            }
        });
    }
    for (auto& t : threads) {
        t.join();
    }
    EXPECT_EQ(succeeded.load(), 8);
}

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    ::testing::AddGlobalTestEnvironment(new ServerEnvironment());
    return RUN_ALL_TESTS();
}
