// MIT License
//
// Copyright (c) 2020-2026 offa
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#include "HTTP.h"
#include "InfluxDB/InfluxDBBuilder.h"
#include "InfluxDB/InfluxDBException.h"
#include "InfluxDB/InfluxDBFactory.h"
#include "InfluxDB/Point.h"
#include "InfluxDB/TimePrecision.h"
#include "mock/CprMock.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <catch2/trompeloeil.hpp>
#include <array>
#include <initializer_list>
#include <optional>
#include <type_traits>
#include <utility>

namespace influxdb::test
{
    SessionMock sessionMock;

    using influxdb::transports::HTTP;
    using trompeloeil::_;
    using trompeloeil::eq;

    const std::array<std::pair<TimePrecision, std::string>, 6> precisionMapping{{
        {TimePrecision::Hours, "h"},
        {TimePrecision::Minutes, "m"},
        {TimePrecision::Seconds, "s"},
        {TimePrecision::MilliSeconds, "ms"},
        {TimePrecision::MicroSeconds, "u"},
        {TimePrecision::NanoSeconds, "ns"},
    }};

    cpr::Response createResponse(const cpr::ErrorCode& code, std::int32_t statusCode, const std::string& text = "<text placeholder>")
    {
        cpr::Error error{};
        error.code = code;
        error.message = "<error message placeholder";

        cpr::Response response{};
        response.error = error;
        response.status_code = statusCode;
        response.text = text;
        return response;
    }

    std::string QueryString(std::initializer_list<cpr::Parameter> parameters)
    {
        return cpr::Parameters{parameters}.GetContent();
    }

    HTTP createHttp(const std::string& url = "http://localhost:8086?db=test")
    {
        resetSessionState();
        return HTTP{url};
    }

    void checkTimeouts(std::chrono::milliseconds expected)
    {
        const auto& timeout = sessionState.currentTimeout();
        REQUIRE(timeout.has_value());
        CHECK(timeout->Milliseconds() == expected.count());

        const auto& connectTimeout = sessionState.currentConnectTimeout();
        REQUIRE(connectTimeout.has_value());
        CHECK(connectTimeout->Milliseconds() == expected.count());
    }

    TEST_CASE("HTTP transport is neither copyable nor movable", "[HttpTest]")
    {
        STATIC_REQUIRE_FALSE(std::is_copy_constructible_v<HTTP>);
        STATIC_REQUIRE_FALSE(std::is_copy_assignable_v<HTTP>);
        STATIC_REQUIRE_FALSE(std::is_move_constructible_v<HTTP>);
        STATIC_REQUIRE_FALSE(std::is_move_assignable_v<HTTP>);
    }

    TEST_CASE("Construction fails on missing url part", "[HttpTest]")
    {
        const auto url = GENERATE(
            std::string{"http://localhost:8086"},
            std::string{"http://localhost:8086?"},
            std::string{"http://localhost:8086!db=test"},
            std::string{"http://localhost:8086?dc=test"},
            std::string{"http://localhost:8086?dbtest"},
            std::string{"http://localhost:8086?db-test"});
        CAPTURE(url);

        REQUIRE_THROWS_AS(HTTP{url}, InfluxDBException);
    }

    TEST_CASE("Construction rejects URL without endpoint", "[HttpTest]")
    {
        const auto url = GENERATE(std::string{"?db=test"}, std::string{"?"});
        CAPTURE(url);

        REQUIRE_THROWS_AS(HTTP{url}, InfluxDBException);
    }

    TEST_CASE("Construction rejects empty database name", "[HttpTest]")
    {
        const auto url = GENERATE(
            std::string{"http://localhost:8086?db="},
            std::string{"http://localhost:8086?db=&precision=s"});
        CAPTURE(url);

        REQUIRE_THROWS_AS(HTTP{url}, InfluxDBException);
    }

    TEST_CASE("Construction accepts database among other query parameters", "[HttpTest]")
    {
        const auto& [url, expectedDatabase] = GENERATE(
            std::pair{"http://localhost:8086?db=test&precision=s", "test"},
            std::pair{"http://localhost:8086?foo=1&db=test", "test"},
            std::pair{"http://localhost:8086?db=my%20db", "my db"},
            std::pair{"http://localhost:8086?db=100%25", "100%"},
            std::pair{"http://localhost:8086?db=100%", "100%"});
        CAPTURE(url, expectedDatabase);

        auto http = createHttp(url);

        REQUIRE_CALL(sessionMock, Post()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_OK));
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, UpdateHeader(_));
        ALLOW_CALL(sessionMock, SetBody(_));
        REQUIRE_CALL(sessionMock, SetParameters(_)).WITH(_1.GetContent() == QueryString({{"db", expectedDatabase}}));

        http.send("content-to-send");
    }

    TEST_CASE("Construction rejects malformed database query parameters", "[HttpTest]")
    {
        const auto& url = GENERATE(
            std::string{"http://localhost:8086?db=test&db=other"},
            std::string{"http://localhost:8086?db"});
        CAPTURE(url);

        CHECK_THROWS_AS(HTTP{url}, InfluxDBException);
    }

    TEST_CASE("Construction settings are applied to the next request", "[HttpTest]")
    {
        resetSessionState();
        HTTP http{"http://localhost:8086?db=test"};

        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

        CHECK(http.ping());
        checkTimeouts(std::chrono::seconds{10});
    }

    TEST_CASE("Construction applies credentials from URL on the next request", "[HttpTest]")
    {
        SECTION("Basic authentication")
        {
            resetSessionState();
            HTTP http{"http://user:pass@localhost:8086?db=test"};

            REQUIRE_CALL(sessionMock, SetAuth(_)).WITH(_1.GetAuthString() == std::string{"user:pass"});
            ALLOW_CALL(sessionMock, SetUrl(_));
            ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

            CHECK(http.ping());
        }

        SECTION("API token authentication")
        {
            resetSessionState();
            HTTP http{"http://s3cr3t@localhost:8086?db=test"};

            REQUIRE_CALL(sessionMock, UpdateHeader(_)).WITH(_1.at("Authorization") == std::string{"Token s3cr3t"});
            ALLOW_CALL(sessionMock, SetUrl(_));
            ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

            CHECK(http.ping());
        }
    }

    TEST_CASE("Builder applies credentials from URL on the next request", "[HttpTest]")
    {
        SECTION("Basic authentication")
        {
            resetSessionState();
            auto db = InfluxDBBuilder::http("http://user:pass@localhost?db=test").connect();
            REQUIRE(db != nullptr);

            REQUIRE_CALL(sessionMock, SetAuth(_)).WITH(_1.GetAuthString() == std::string{"user:pass"});
            ALLOW_CALL(sessionMock, SetUrl(_));
            ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

            CHECK(db->ping());
        }

        SECTION("API token authentication")
        {
            resetSessionState();
            auto db = InfluxDBBuilder::http("http://s3cr3t@localhost?db=test").connect();
            REQUIRE(db != nullptr);

            REQUIRE_CALL(sessionMock, UpdateHeader(_)).WITH(_1.at("Authorization") == std::string{"Token s3cr3t"});
            ALLOW_CALL(sessionMock, SetUrl(_));
            ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

            CHECK(db->ping());
        }
    }

    TEST_CASE("Builder setters return lvalue references", "[HttpTest]")
    {
        auto builder = InfluxDBBuilder::http("http://localhost:8086?db=test");

        static_assert(std::is_same_v<decltype(builder.setBasicAuthentication("user", "pass")), InfluxDBBuilder&>);
        static_assert(std::is_same_v<decltype(builder.setAuthToken("token")), InfluxDBBuilder&>);
        static_assert(std::is_same_v<decltype(builder.setProxy(Proxy{"https://proxy-server:1234"})), InfluxDBBuilder&>);
        static_assert(std::is_same_v<decltype(builder.setTimeout(std::chrono::seconds{1})), InfluxDBBuilder&>);
        static_assert(std::is_same_v<decltype(builder.setVerifyCertificate(false)), InfluxDBBuilder&>);

        CHECK(&builder.setBasicAuthentication("user", "pass") == &builder);
        CHECK(&builder.setAuthToken("token") == &builder);
        CHECK(&builder.setProxy(Proxy{"https://proxy-server:1234"}) == &builder);
        CHECK(&builder.setTimeout(std::chrono::seconds{1}) == &builder);
        CHECK(&builder.setVerifyCertificate(false) == &builder);
    }

    TEST_CASE("Builder cannot be configured or connected after connect", "[HttpTest]")
    {
        auto builder = InfluxDBBuilder::http("http://localhost:8086?db=test");
        auto db = builder.connect();
        REQUIRE(db != nullptr);

        CHECK_THROWS_AS(builder.connect(), InfluxDBException);
        CHECK_THROWS_AS(builder.setBasicAuthentication("user", "pass"), InfluxDBException);
        CHECK_THROWS_AS(builder.setAuthToken("token"), InfluxDBException);
        CHECK_THROWS_AS(builder.setProxy(Proxy{"https://proxy-server:1234"}), InfluxDBException);
        CHECK_THROWS_AS(builder.setTimeout(std::chrono::seconds{1}), InfluxDBException);
        CHECK_THROWS_AS(builder.setVerifyCertificate(false), InfluxDBException);
    }

    TEST_CASE("Builder applies configuration on connect", "[HttpTest]")
    {
        resetSessionState();
        constexpr std::chrono::seconds timeout{3};

        auto db = InfluxDBBuilder::http("http://localhost:8086?db=test")
                      .setBasicAuthentication("user", "pass")
                      .setProxy(Proxy{"https://proxy-server:1234"})
                      .setTimeout(timeout)
                      .setVerifyCertificate(false)
                      .connect();
        REQUIRE(db != nullptr);

        REQUIRE_CALL(sessionMock, SetAuth(_)).WITH(_1.GetAuthString() == std::string{"user:pass"});
        REQUIRE_CALL(sessionMock, SetProxies(_)).WITH(_1["http"] == std::string{"https://proxy-server:1234"} && _1["https"] == std::string{"https://proxy-server:1234"});
        REQUIRE_CALL(sessionMock, SetVerifySsl(_)).WITH(bool{_1} == false);
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

        CHECK(db->ping());
        checkTimeouts(timeout);
    }

    TEST_CASE("Builder authentication overrides URL credentials", "[HttpTest]")
    {
        resetSessionState();

        auto db = InfluxDBBuilder::http("http://user:pass@localhost:8086?db=test")
                      .setAuthToken("builder-token")
                      .connect();
        REQUIRE(db != nullptr);

        REQUIRE_CALL(sessionMock, UpdateHeader(_)).WITH(_1.at("Authorization") == std::string{"Token builder-token"});
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

        CHECK(db->ping());
    }

    TEST_CASE("Builder preserves HTTP default timeout", "[HttpTest]")
    {
        resetSessionState();

        auto db = InfluxDBBuilder::http("http://localhost:8086?db=test").connect();
        REQUIRE(db != nullptr);

        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

        CHECK(db->ping());
        checkTimeouts(std::chrono::seconds{10});
    }

    TEST_CASE("Builder is movable but not copyable", "[HttpTest]")
    {
        static_assert(std::is_move_constructible_v<InfluxDBBuilder>);
        static_assert(std::is_move_assignable_v<InfluxDBBuilder>);
        static_assert(!std::is_copy_constructible_v<InfluxDBBuilder>);
        static_assert(!std::is_copy_assignable_v<InfluxDBBuilder>);

        auto builder = InfluxDBBuilder::http("http://localhost:8086?db=test");
        auto moved = std::move(builder);

        CHECK_THROWS_AS(builder.connect(), InfluxDBException);
        CHECK(moved.connect() != nullptr);
    }

    TEST_CASE("Factory builds credential-free URL with resolved port", "[HttpTest]")
    {
        resetSessionState();
        REQUIRE_CALL(sessionMock, SetAuth(_)).WITH(_1.GetAuthString() == std::string{"user:pass"});
        REQUIRE_CALL(sessionMock, SetUrl(eq("http://localhost:8086/write")));
        REQUIRE_CALL(sessionMock, UpdateHeader(_)).WITH(_1.at("Content-Type") == "text/plain");
        REQUIRE_CALL(sessionMock, SetBody(_));
        REQUIRE_CALL(sessionMock, SetParameters(_)).WITH(_1.GetContent() == QueryString({{"db", "test"}}));
        REQUIRE_CALL(sessionMock, Post()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_OK));

        auto db = InfluxDBFactory::Get("http://user:pass@localhost?db=test");
        db->write(Point{"measurement"}.addField("value", 1));
    }

    TEST_CASE("Send sets parameters", "[HttpTest]")
    {
        auto http = createHttp();
        const std::string data{"content-to-send"};

        REQUIRE_CALL(sessionMock, Post()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_OK));
        REQUIRE_CALL(sessionMock, SetUrl(eq("http://localhost:8086/write")));
        REQUIRE_CALL(sessionMock, UpdateHeader(_)).WITH(_1.at("Content-Type") == "text/plain");
        REQUIRE_CALL(sessionMock, SetBody(_)).WITH(_1.str() == data);
        REQUIRE_CALL(sessionMock, SetParameters(_)).WITH(_1.GetContent() == QueryString({{"db", "test"}}));

        http.send(std::string{data});
    }

    TEST_CASE("Send fails on unsuccessful execution", "[HttpTest]")
    {
        auto http = createHttp();

        REQUIRE_CALL(sessionMock, Post()).RETURN(createResponse(cpr::ErrorCode::SEND_ERROR, cpr::status::HTTP_OK));
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, UpdateHeader(_));
        ALLOW_CALL(sessionMock, SetBody(_));
        ALLOW_CALL(sessionMock, SetParameters(_));

        REQUIRE_THROWS_AS(http.send("content"), InfluxDBException);
    }

    TEST_CASE("Send accepts successful response", "[HttpTest]")
    {
        auto http = createHttp();

        REQUIRE_CALL(sessionMock, Post()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_OK));
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, UpdateHeader(_));
        ALLOW_CALL(sessionMock, SetBody(_));
        ALLOW_CALL(sessionMock, SetParameters(_));

        http.send("content");
    }

    TEST_CASE("Send throws on unsuccessful response", "[HttpTest]")
    {
        auto http = createHttp();

        REQUIRE_CALL(sessionMock, Post()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NOT_FOUND));
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, UpdateHeader(_));
        ALLOW_CALL(sessionMock, SetBody(_));
        ALLOW_CALL(sessionMock, SetParameters(_));

        REQUIRE_THROWS_AS(http.send("content"), InfluxDBException);
    }

    TEST_CASE("Query sets parameters", "[HttpTest]")
    {
        auto http = createHttp();
        const std::string query{"/12?ab=cd"};

        REQUIRE_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_OK, "query-result"));
        REQUIRE_CALL(sessionMock, SetUrl(eq("http://localhost:8086/query")));
        REQUIRE_CALL(sessionMock, SetParameters(_)).WITH(_1.GetContent() == QueryString({{"db", "test"}, {"q", query}}));

        CHECK(http.query(query) == "query-result");
    }

    TEST_CASE("Query fails on unsuccessful execution", "[HttpTest]")
    {
        auto http = createHttp();

        REQUIRE_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::COULDNT_CONNECT, cpr::status::HTTP_OK));
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, SetParameters(_));

        REQUIRE_THROWS_AS(http.query("/12?ab=cd"), InfluxDBException);
    }

    TEST_CASE("Query accepts successful response", "[HttpTest]")
    {
        auto http = createHttp();

        REQUIRE_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_OK, "query-result"));
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, SetParameters(_));

        CHECK(http.query("/12?ab=cd") == "query-result");
    }

    TEST_CASE("Query throws on unsuccessful response", "[HttpTest]")
    {
        auto http = createHttp();

        REQUIRE_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_BAD_GATEWAY));
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, SetParameters(_));

        REQUIRE_THROWS_AS(http.query("/12?ab=cd"), InfluxDBException);
    }

    TEST_CASE("Create database sets parameters", "[HttpTest]")
    {
        auto http = createHttp();

        REQUIRE_CALL(sessionMock, Post()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_OK));
        REQUIRE_CALL(sessionMock, SetUrl(eq("http://localhost:8086/query")));
        REQUIRE_CALL(sessionMock, SetParameters(_)).WITH(_1.GetContent() == QueryString({{"q", "CREATE DATABASE \"test\""}}));

        http.createDatabase();
    }

    TEST_CASE("Create database quotes and escapes the database name", "[HttpTest]")
    {
        const auto& [url, expectedQuery] = GENERATE(
            std::pair{"http://localhost:8086?db=my%20db", "CREATE DATABASE \"my db\""},
            std::pair{"http://localhost:8086?db=a%22b%5Cc", "CREATE DATABASE \"a\\\"b\\\\c\""},
            std::pair{"http://localhost:8086?db=%22%20OR%201%3D1", "CREATE DATABASE \"\\\" OR 1=1\""});
        CAPTURE(url, expectedQuery);

        auto http = createHttp(url);

        REQUIRE_CALL(sessionMock, Post()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_OK));
        ALLOW_CALL(sessionMock, SetUrl(_));
        REQUIRE_CALL(sessionMock, SetParameters(_)).WITH(_1.GetContent() == QueryString({{"q", expectedQuery}}));

        http.createDatabase();
    }

    TEST_CASE("Create database fails on unsuccessful execution", "[HttpTest]")
    {
        auto http = createHttp();

        REQUIRE_CALL(sessionMock, Post()).RETURN(createResponse(cpr::ErrorCode::UNKNOWN_ERROR, cpr::status::HTTP_OK));
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, SetParameters(_));

        REQUIRE_THROWS_AS(http.createDatabase(), InfluxDBException);
    }

    TEST_CASE("Create database accepts successful response", "[HttpTest]")
    {
        auto http = createHttp();

        REQUIRE_CALL(sessionMock, Post()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_OK));
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, SetParameters(_));

        http.createDatabase();
    }

    TEST_CASE("Create database throws on unsuccessful response", "[HttpTest]")
    {
        auto http = createHttp();

        REQUIRE_CALL(sessionMock, Post()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_BAD_GATEWAY));
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, SetParameters(_));

        REQUIRE_THROWS_AS(http.createDatabase(), InfluxDBException);
    }

    TEST_CASE("Create database throws on InfluxDB error payload", "[HttpTest]")
    {
        const auto body = GENERATE(
            std::string{R"({"error": "database creation failed"})"},
            std::string{R"({"results": [{"statement_id": 0, "error": "database creation failed"}]})"});
        CAPTURE(body);

        auto http = createHttp();

        REQUIRE_CALL(sessionMock, Post()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_OK, body));
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, SetParameters(_));

        REQUIRE_THROWS_AS(http.createDatabase(), InfluxDBException);
    }

    TEST_CASE("Create database accepts JSON response without errors", "[HttpTest]")
    {
        auto http = createHttp();

        REQUIRE_CALL(sessionMock, Post()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_OK, R"({"results": [{"statement_id": 0}]})"));
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, SetParameters(_));

        CHECK_NOTHROW(http.createDatabase());
    }

    TEST_CASE("Set authentication is applied to the next request", "[HttpTest]")
    {
        auto http = createHttp();
        http.setBasicAuthentication("user0", "pass0");

        REQUIRE_CALL(sessionMock, SetAuth(_)).WITH(_1.GetAuthString() == std::string{"user0:pass0"});
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

        CHECK(http.ping());
    }

    TEST_CASE("Set auth token is applied to the next request", "[HttpTest]")
    {
        auto http = createHttp();
        http.setAuthToken("not-a-real-api-token");

        REQUIRE_CALL(sessionMock, UpdateHeader(_)).WITH(_1.at("Authorization") == "Token not-a-real-api-token");
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

        CHECK(http.ping());
        CHECK(sessionState.currentHeaders().at("Authorization") == "Token not-a-real-api-token");
    }

    TEST_CASE("Set proxy without authentication", "[HttpTest]")
    {
        auto http = createHttp();
        http.setProxy(Proxy{"https://proxy-server:1234"});

        REQUIRE_CALL(sessionMock, SetProxies(_)).WITH(_1["http"] == std::string{"https://proxy-server:1234"} && _1["https"] == std::string{"https://proxy-server:1234"});
        FORBID_CALL(sessionMock, SetProxyAuth(_));
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

        CHECK(http.ping());
    }

    TEST_CASE("Set proxy with authentication", "[HttpTest]")
    {
        using namespace std::string_literals;
        auto http = createHttp();
        http.setProxy(Proxy{"https://auth-proxy-server:1234", Proxy::Auth{"abc", "def"}});

        REQUIRE_CALL(sessionMock, SetProxies(_)).WITH(_1["http"] == std::string{"https://auth-proxy-server:1234"} && _1["https"] == std::string{"https://auth-proxy-server:1234"});
        REQUIRE_CALL(sessionMock, SetProxyAuth(_)).WITH(_1.GetUsername("http") == "abc"s && _1.GetPassword("http") == "def"s && _1.GetUsername("https") == "abc"s && _1.GetPassword("https") == "def"s);
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

        CHECK(http.ping());
    }

    TEST_CASE("Set unauthenticated proxy clears previous authentication", "[HttpTest]")
    {
        auto http = createHttp();
        http.setProxy(Proxy{"https://auth-proxy-server:1234", Proxy::Auth{"abc", "def"}});
        http.setProxy(Proxy{"https://proxy-server:1234"});

        REQUIRE_CALL(sessionMock, SetProxies(_)).WITH(_1["http"] == std::string{"https://proxy-server:1234"} && _1["https"] == std::string{"https://proxy-server:1234"});
        FORBID_CALL(sessionMock, SetProxyAuth(_));
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

        CHECK(http.ping());
    }

    TEST_CASE("Set authenticated proxy replaces unauthenticated proxy", "[HttpTest]")
    {
        using namespace std::string_literals;
        auto http = createHttp();
        http.setProxy(Proxy{"https://proxy-server:1234"});
        http.setProxy(Proxy{"https://auth-proxy-server:1234", Proxy::Auth{"abc", "def"}});

        REQUIRE_CALL(sessionMock, SetProxies(_)).WITH(_1["http"] == std::string{"https://auth-proxy-server:1234"} && _1["https"] == std::string{"https://auth-proxy-server:1234"});
        REQUIRE_CALL(sessionMock, SetProxyAuth(_)).WITH(_1.GetUsername("http") == "abc"s && _1.GetPassword("http") == "def"s && _1.GetUsername("https") == "abc"s && _1.GetPassword("https") == "def"s);
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

        CHECK(http.ping());
    }

    TEST_CASE("Proxy authentication combines with endpoint authentication", "[HttpTest]")
    {
        using namespace std::string_literals;
        auto http = createHttp();
        http.setBasicAuthentication("endpoint-user", "endpoint-pass");
        http.setProxy(Proxy{"https://auth-proxy-server:1234", Proxy::Auth{"proxy-user", "proxy-pass"}});

        REQUIRE_CALL(sessionMock, SetAuth(_)).WITH(_1.GetAuthString() == "endpoint-user:endpoint-pass"s);
        REQUIRE_CALL(sessionMock, SetProxies(_)).WITH(_1["http"] == std::string{"https://auth-proxy-server:1234"} && _1["https"] == std::string{"https://auth-proxy-server:1234"});
        REQUIRE_CALL(sessionMock, SetProxyAuth(_)).WITH(_1.GetUsername("http") == "proxy-user"s && _1.GetPassword("http") == "proxy-pass"s && _1.GetUsername("https") == "proxy-user"s && _1.GetPassword("https") == "proxy-pass"s);
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

        CHECK(http.ping());
    }

    TEST_CASE("Builder configures authenticated proxy for requests", "[HttpTest]")
    {
        using namespace std::string_literals;
        resetSessionState();
        auto db = InfluxDBBuilder::http("http://localhost:8086?db=test")
                      .setProxy(Proxy{"https://proxy-server:1234", Proxy::Auth{"proxy-user", "proxy-pass"}})
                      .connect();
        REQUIRE(db != nullptr);

        REQUIRE_CALL(sessionMock, SetProxies(_)).WITH(_1["http"] == std::string{"https://proxy-server:1234"} && _1["https"] == std::string{"https://proxy-server:1234"});
        REQUIRE_CALL(sessionMock, SetProxyAuth(_)).WITH(_1.GetUsername("http") == "proxy-user"s && _1.GetPassword("http") == "proxy-pass"s && _1.GetUsername("https") == "proxy-user"s && _1.GetPassword("https") == "proxy-pass"s);
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

        CHECK(db->ping());
    }

    TEST_CASE("Set certificate verification", "[HttpTest]")
    {
        auto http = createHttp();
        ALLOW_CALL(sessionMock, SetUrl(_));

        http.setVerifyCertificate(false);
        REQUIRE_CALL(sessionMock, SetVerifySsl(_)).WITH(bool{_1} == false);
        ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));
        CHECK(http.ping());

        http.setVerifyCertificate(true);
        REQUIRE_CALL(sessionMock, SetVerifySsl(_)).WITH(bool{_1} == true);
        ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));
        CHECK(http.ping());
    }

    TEST_CASE("Set timeout sets timeouts on the next request", "[HttpTest]")
    {
        constexpr std::chrono::seconds timeout{3};
        auto http = createHttp();
        http.setTimeout(timeout);

        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

        CHECK(http.ping());
        checkTimeouts(timeout);
    }

    TEST_CASE("Requests share one connection pool", "[HttpTest]")
    {
        auto http = createHttp();
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

        REQUIRE(http.ping());
        const auto firstPoolId = sessionState.currentConnectionPoolId();
        REQUIRE(firstPoolId.has_value());

        REQUIRE(http.ping());
        CHECK(sessionState.currentConnectionPoolId() == firstPoolId);
    }

    TEST_CASE("Set time precision sets the write precision parameter", "[HttpTest]")
    {
        const auto& [precision, value] = GENERATE(from_range(precisionMapping));
        CAPTURE(precision, value);

        auto http = createHttp();

        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, UpdateHeader(_));
        ALLOW_CALL(sessionMock, SetBody(_));

        SECTION("Set on send")
        {
            ALLOW_CALL(sessionMock, Post()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_OK));

            const auto expected = QueryString({{"db", "test"}, {"precision", value}});
            REQUIRE_CALL(sessionMock, SetParameters(_)).WITH(_1.GetContent() == expected);

            http.setTimePrecision(precision);
            http.send("content-to-send");
        }

        SECTION("Not applied on query")
        {
            const std::string query = "/12?ab=cd";
            ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_OK, "query-result"));

            const auto expected = QueryString({{"db", "test"}, {"q", query}});
            REQUIRE_CALL(sessionMock, SetParameters(_)).WITH(_1.GetContent() == expected);

            http.setTimePrecision(precision);
            CHECK(http.query(query) == "query-result");
        }
    }

    TEST_CASE("Execute sets parameters", "[HttpTest]")
    {
        auto http = createHttp();
        const std::string cmd{"show databases"};

        REQUIRE_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_OK, "response-of-execute"));
        REQUIRE_CALL(sessionMock, SetUrl(eq("http://localhost:8086/query")));
        REQUIRE_CALL(sessionMock, SetParameters(_)).WITH(_1.GetContent() == QueryString({{"db", "test"}, {"q", cmd}}));

        CHECK(http.execute(cmd) == "response-of-execute");
    }

    TEST_CASE("Execute fails on unsuccessful execution", "[HttpTest]")
    {
        auto http = createHttp();

        REQUIRE_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::COULDNT_CONNECT, cpr::status::HTTP_OK));
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, SetParameters(_));

        REQUIRE_THROWS_AS(http.execute("fail-execution"), InfluxDBException);
    }

    TEST_CASE("Execute accepts successful response", "[HttpTest]")
    {
        auto http = createHttp();

        REQUIRE_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_OK, "response-of-execute"));
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, SetParameters(_));

        CHECK(http.execute("show databases") == "response-of-execute");
    }

    TEST_CASE("Execute throws on unsuccessful response", "[HttpTest]")
    {
        auto http = createHttp();

        REQUIRE_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NOT_FOUND));
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, SetParameters(_));

        REQUIRE_THROWS_AS(http.execute("fail-execution"), InfluxDBException);
    }

    TEST_CASE("Execute throws on InfluxDB error payload", "[HttpTest]")
    {
        const auto body = GENERATE(
            std::string{R"({"error": "database not found"})"},
            std::string{R"({"results": [{"statement_id": 0, "error": "error parsing query"}]})"},
            std::string{R"({"code": "invalid", "message": "invalid query"})"});
        CAPTURE(body);

        auto http = createHttp();

        REQUIRE_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_OK, body));
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, SetParameters(_));

        REQUIRE_THROWS_AS(http.execute("show databases"), InfluxDBException);
    }

    TEST_CASE("Execute accepts JSON response without errors", "[HttpTest]")
    {
        const auto body = GENERATE(
            std::string{},
            std::string{R"({"results": [{"statement_id": 0}]})"},
            std::string{R"({"results": [{"statement_id": 0, "error": null}]})"});
        CAPTURE(body);

        auto http = createHttp();

        REQUIRE_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_OK, body));
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, SetParameters(_));

        CHECK(http.execute("show databases") == body);
    }

    TEST_CASE("Ping returns true if successful", "[HttpTest]")
    {
        REQUIRE_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT, "response-content"));
        ALLOW_CALL(sessionMock, SetUrl(_));

        auto http = createHttp();
        CHECK(http.ping());
    }

    TEST_CASE("Ping returns false if unsuccessful", "[HttpTest]")
    {
        REQUIRE_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::COULDNT_CONNECT, cpr::status::HTTP_NOT_FOUND, "response-content"));
        ALLOW_CALL(sessionMock, SetUrl(_));

        auto http = createHttp();
        CHECK_FALSE(http.ping());
    }

    TEST_CASE("Request state does not leak between operations", "[HttpTest]")
    {
        auto http = createHttp();

        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, SetParameters(_));
        ALLOW_CALL(sessionMock, UpdateHeader(_));
        ALLOW_CALL(sessionMock, SetBody(_));
        ALLOW_CALL(sessionMock, Post()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_OK));
        ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT, "result"));

        http.send("payload");
        REQUIRE(sessionState.currentBody().has_value());
        REQUIRE(sessionState.currentBody()->str() == "payload");

        SECTION("query leaves the write body behind")
        {
            CHECK(http.query("SELECT 1") == "result");
            CHECK_FALSE(sessionState.currentBody().has_value());
        }

        SECTION("execute leaves the write body behind")
        {
            CHECK(http.execute("SHOW DATABASES") == "result");
            CHECK_FALSE(sessionState.currentBody().has_value());
        }

        SECTION("create database does not retain request headers")
        {
            http.createDatabase();
            CHECK_FALSE(sessionState.currentBody().has_value());
            CHECK(sessionState.currentHeaders().count("Content-Type") == 0);
        }

        SECTION("ping does not inherit body or request headers")
        {
            CHECK(http.ping());
            CHECK_FALSE(sessionState.currentBody().has_value());
            CHECK(sessionState.currentHeaders().empty());
        }
    }

    TEST_CASE("Authentication does not leak into unauthenticated requests", "[HttpTest]")
    {
        auto authenticated = createHttp();
        authenticated.setAuthToken("secret");

        REQUIRE_CALL(sessionMock, UpdateHeader(_)).WITH(_1.at("Authorization") == "Token secret");
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));
        CHECK(authenticated.ping());
        REQUIRE(sessionState.currentHeaders().at("Authorization") == "Token secret");

        auto unauthenticated = createHttp("http://localhost:8086?db=plain");
        CHECK(unauthenticated.ping());
        CHECK(sessionState.currentHeaders().count("Authorization") == 0);
    }

    TEST_CASE("Token authentication coexists with request headers", "[HttpTest]")
    {
        auto http = createHttp();
        http.setAuthToken("secret");

        REQUIRE_CALL(sessionMock, UpdateHeader(_)).WITH(_1.contains("Authorization") && _1.at("Authorization") == "Token secret");
        REQUIRE_CALL(sessionMock, UpdateHeader(_)).WITH(_1.contains("Content-Type") && _1.at("Content-Type") == "text/plain");
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, SetParameters(_));
        ALLOW_CALL(sessionMock, SetBody(_));
        ALLOW_CALL(sessionMock, Post()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_OK));

        http.send("payload");

        CHECK(sessionState.currentHeaders().at("Authorization") == "Token secret");
        CHECK(sessionState.currentHeaders().at("Content-Type") == "text/plain");
    }

    TEST_CASE("Authentication is reapplied to every request", "[HttpTest]")
    {
        SECTION("Token authentication")
        {
            auto http = createHttp();
            http.setAuthToken("secret");

            REQUIRE_CALL(sessionMock, UpdateHeader(_)).WITH(_1.at("Authorization") == "Token secret").TIMES(2);
            ALLOW_CALL(sessionMock, SetUrl(_));
            ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

            CHECK(http.ping());
            CHECK(sessionState.currentHeaders().at("Authorization") == "Token secret");
            CHECK(http.ping());
            CHECK(sessionState.currentHeaders().at("Authorization") == "Token secret");
        }

        SECTION("Basic authentication")
        {
            auto http = createHttp();
            http.setBasicAuthentication("user", "pass");

            REQUIRE_CALL(sessionMock, SetAuth(_)).WITH(_1.GetAuthString() == std::string{"user:pass"}).TIMES(2);
            ALLOW_CALL(sessionMock, SetUrl(_));
            ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

            CHECK(http.ping());
            CHECK(http.ping());
        }
    }

    TEST_CASE("Proxy and TLS configuration is reapplied to every request", "[HttpTest]")
    {
        SECTION("Proxy")
        {
            auto http = createHttp();
            http.setProxy(Proxy{"https://proxy-server:1234"});

            REQUIRE_CALL(sessionMock, SetProxies(_)).WITH(_1["http"] == std::string{"https://proxy-server:1234"} && _1["https"] == std::string{"https://proxy-server:1234"}).TIMES(2);
            ALLOW_CALL(sessionMock, SetUrl(_));
            ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

            CHECK(http.ping());
            CHECK(http.ping());
        }

        SECTION("Proxy authentication")
        {
            using namespace std::string_literals;
            auto http = createHttp();
            http.setProxy(Proxy{"https://auth-proxy-server:1234", Proxy::Auth{"abc", "def"}});

            REQUIRE_CALL(sessionMock, SetProxies(_)).WITH(_1["http"] == std::string{"https://auth-proxy-server:1234"} && _1["https"] == std::string{"https://auth-proxy-server:1234"}).TIMES(2);
            REQUIRE_CALL(sessionMock, SetProxyAuth(_)).WITH(_1.GetUsername("http") == "abc"s && _1.GetPassword("http") == "def"s && _1.GetUsername("https") == "abc"s && _1.GetPassword("https") == "def"s).TIMES(2);
            ALLOW_CALL(sessionMock, SetUrl(_));
            ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

            CHECK(http.ping());
            CHECK(http.ping());
        }

        SECTION("TLS certificate verification")
        {
            auto http = createHttp();
            http.setVerifyCertificate(false);

            REQUIRE_CALL(sessionMock, SetVerifySsl(_)).WITH(bool{_1} == false).TIMES(2);
            ALLOW_CALL(sessionMock, SetUrl(_));
            ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

            CHECK(http.ping());
            CHECK(http.ping());
        }
    }

    TEST_CASE("Timeout is reapplied to every request", "[HttpTest]")
    {
        constexpr std::chrono::seconds timeout{3};
        auto http = createHttp();
        http.setTimeout(timeout);

        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

        CHECK(http.ping());
        checkTimeouts(timeout);

        CHECK(http.ping());
        checkTimeouts(timeout);
    }

    TEST_CASE("Time precision is reapplied to every applicable request", "[HttpTest]")
    {
        auto http = createHttp();
        http.setTimePrecision(TimePrecision::Seconds);

        const auto expected = QueryString({{"db", "test"}, {"precision", "s"}});
        REQUIRE_CALL(sessionMock, SetParameters(_)).WITH(_1.GetContent() == expected).TIMES(2);
        ALLOW_CALL(sessionMock, SetUrl(_));
        ALLOW_CALL(sessionMock, UpdateHeader(_));
        ALLOW_CALL(sessionMock, SetBody(_));
        ALLOW_CALL(sessionMock, Post()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_OK));

        http.send("first");
        http.send("second");
    }

    TEST_CASE("Execute and create database do not include time precision", "[HttpTest]")
    {
        auto http = createHttp();
        http.setTimePrecision(TimePrecision::Seconds);

        ALLOW_CALL(sessionMock, SetUrl(_));
        REQUIRE_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_OK, "result"));
        REQUIRE_CALL(sessionMock, SetParameters(_)).WITH(_1.GetContent() == QueryString({{"db", "test"}, {"q", "SHOW DATABASES"}}));
        CHECK(http.execute("SHOW DATABASES") == "result");

        ALLOW_CALL(sessionMock, Post()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_OK));
        REQUIRE_CALL(sessionMock, SetParameters(_)).WITH(_1.GetContent() == QueryString({{"q", "CREATE DATABASE \"test\""}}));
        http.createDatabase();
    }

    TEST_CASE("Switching authentication modes replaces the previous mode", "[HttpTest]")
    {
        SECTION("Token then basic authentication")
        {
            auto http = createHttp();
            http.setAuthToken("old-token");

            REQUIRE_CALL(sessionMock, UpdateHeader(_)).WITH(_1.at("Authorization") == "Token old-token");
            ALLOW_CALL(sessionMock, SetUrl(_));
            ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));
            CHECK(http.ping());
            REQUIRE(sessionState.currentHeaders().at("Authorization") == "Token old-token");

            http.setBasicAuthentication("user", "pass");

            FORBID_CALL(sessionMock, UpdateHeader(_));
            REQUIRE_CALL(sessionMock, SetAuth(_)).WITH(_1.GetAuthString() == std::string{"user:pass"});
            ALLOW_CALL(sessionMock, SetUrl(_));
            ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));
            CHECK(http.ping());
            CHECK(sessionState.currentHeaders().count("Authorization") == 0);
        }

        SECTION("Basic then token authentication")
        {
            auto http = createHttp();
            http.setBasicAuthentication("user", "pass");

            REQUIRE_CALL(sessionMock, SetAuth(_)).WITH(_1.GetAuthString() == std::string{"user:pass"});
            ALLOW_CALL(sessionMock, SetUrl(_));
            ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));
            CHECK(http.ping());

            http.setAuthToken("new-token");

            FORBID_CALL(sessionMock, SetAuth(_));
            REQUIRE_CALL(sessionMock, UpdateHeader(_)).WITH(_1.at("Authorization") == "Token new-token");
            ALLOW_CALL(sessionMock, SetUrl(_));
            ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));
            CHECK(http.ping());
            CHECK(sessionState.currentHeaders().at("Authorization") == "Token new-token");
        }
    }

    TEST_CASE("Last authentication setter wins", "[HttpTest]")
    {
        SECTION("Basic authentication after token")
        {
            auto http = createHttp();
            http.setAuthToken("old-token");
            http.setBasicAuthentication("user", "pass");

            FORBID_CALL(sessionMock, UpdateHeader(_));
            REQUIRE_CALL(sessionMock, SetAuth(_)).WITH(_1.GetAuthString() == std::string{"user:pass"});
            ALLOW_CALL(sessionMock, SetUrl(_));
            ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

            CHECK(http.ping());
            CHECK(sessionState.currentHeaders().count("Authorization") == 0);
        }

        SECTION("Token authentication after basic")
        {
            auto http = createHttp();
            http.setBasicAuthentication("user", "pass");
            http.setAuthToken("new-token");

            FORBID_CALL(sessionMock, SetAuth(_));
            REQUIRE_CALL(sessionMock, UpdateHeader(_)).WITH(_1.at("Authorization") == "Token new-token");
            ALLOW_CALL(sessionMock, SetUrl(_));
            ALLOW_CALL(sessionMock, Get()).RETURN(createResponse(cpr::ErrorCode::OK, cpr::status::HTTP_NO_CONTENT));

            CHECK(http.ping());
            CHECK(sessionState.currentHeaders().at("Authorization") == "Token new-token");
        }
    }
}
