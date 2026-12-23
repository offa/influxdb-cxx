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

#include "PointTestSupport.h"
#include "SystemTestEnvironment.h"
#include "SystemTestServer.h"
#include "InfluxDB/InfluxDBBuilder.h"
#include "InfluxDB/InfluxDBException.h"
#include "InfluxDB/Point.h"
#include "InfluxDB/TimePrecision.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <string>
#include <string_view>

namespace influxdb::test
{
    using namespace std::chrono_literals;
    using Catch::Matchers::WithinULP;

    namespace
    {
        constexpr std::chrono::sys_time<std::chrono::nanoseconds> toNanoseconds(std::chrono::nanoseconds duration)
        {
            return std::chrono::sys_time<std::chrono::nanoseconds>{duration};
        }

        std::string measurement(std::string_view label)
        {
            return uniqueName(label);
        }
    }

    TEST_CASE("Connection configuration", "[SystemTest]")
    {
        enum class ClientPath
        {
            Factory,
            Builder
        };

        const auto [caseName, clientPath] = GENERATE(table<std::string, ClientPath>({
            {"Connect through factory", ClientPath::Factory},
            {"Connect through builder", ClientPath::Builder},
        }));
        CAPTURE(caseName);

        auto& server = systemTestServer();
        auto db = clientPath == ClientPath::Factory
                      ? server.connectThroughFactory()
                      : server.connect();
        const auto response = db->execute("show databases");
        CHECK_FALSE(response.empty());
    }

    TEST_CASE("Ping", "[SystemTest]")
    {
        SECTION("Ping up and running instance")
        {
            auto db = systemTestServer().connect();
            CHECK(db->ping());
        }

        SECTION("Ping nonexistent instance")
        {
            auto builder = InfluxDBBuilder::http(makeDatabaseUrl(ServerEndpoint{"not-existing-instance", 8086, "ignore"}));
            auto nonexistent = builder.setTimeout(2s).connect();
            CHECK_FALSE(nonexistent->ping());
        }
    }

    TEST_CASE("Query on missing database", "[SystemTest]")
    {
        auto db = systemTestServer().connect(uniqueName("missing"));

        SECTION("Query on non existing database throws")
        {
            CHECK_THROWS_AS(db->query("select * from x"), InfluxDBException);
        }

        SECTION("Execute on non existing database throws")
        {
            CHECK_THROWS_AS(db->execute("select * from x"), InfluxDBException);
        }
    }

    TEST_CASE("Database creation", "[SystemTest]")
    {
        auto& server = systemTestServer();
        if (server.config().api != ServerApi::V1)
        {
            SKIP("Creating databases through the client is a v1 operation");
        }

        const auto name = uniqueName("created");
        struct RemoveDatabase
        {
            SystemTestServer& server;
            std::string name;
            ~RemoveDatabase()
            {
                try
                {
                    server.dropDatabase(name);
                }
                catch (...)
                {
                }
            }
        } cleanup{server, name};

        auto db = server.connect(name);
        db->createDatabaseIfNotExists();
        CHECK(server.databaseExists(name));

        const auto sentinel = measurement("idempotence");
        db->write(Point{sentinel}.addField("value", 1));
        REQUIRE(countPoints(*db, sentinel) == 1);

        db->createDatabaseIfNotExists();
        CHECK(countPoints(*db, sentinel) == 1);
        CHECK(server.databaseExists(name));
    }

    TEST_CASE("Write point", "[SystemTest]")
    {
        auto db = systemTestServer().connect();

        SECTION("Write point")
        {
            const auto name = measurement("single");
            CHECK(countPoints(*db, name) == 0);

            db->write(Point{name}.addField("value", 20));
            CHECK(countPoints(*db, name) == 1);
        }

        SECTION("Write multiple points")
        {
            const auto name = measurement("multiple");
            constexpr std::array values{0, 1, 2, 2};
            for (std::size_t i = 0; i < values.size(); ++i)
            {
                db->write(Point{name}.addField("n", values[i]));
                CHECK(countPoints(*db, name) == i + 1);
            }
        }

        SECTION("Write multiple points by container")
        {
            const auto name = measurement("container");
            db->write({Point{name}.addField("n", 0),
                       Point{name}.addField("n", 1),
                       Point{name}.addField("n", 2)});
            CHECK(countPoints(*db, name) == 3);
        }

        SECTION("Write of invalid line protocol throws")
        {
            CHECK_THROWS_AS(db->write(Point{"test,this=is ,,====,, invalid"}), InfluxDBException);
        }
    }

    TEST_CASE("Query points", "[SystemTest]")
    {
        auto db = systemTestServer().connect();

        SECTION("Query point")
        {
            const auto name = measurement("point");
            db->write(Point{name}.addField("value", 20));

            const auto response = db->query(std::format(R"(select * from "{}")", name));
            REQUIRE(response.size() == 1);

            const auto& point = response[0];
            const auto& fields = point.getFields();
            CHECK(point.getName() == name);
            REQUIRE(fields.size() == 1);
            CHECK(fields[0].first == "value");
            checkField(point, "value", std::int64_t{20});
            CHECK(point.getTags().empty());
        }

        SECTION("Query point with no matches")
        {
            const auto response = db->query(std::format(R"(select * from "{}")", measurement("nothing")));
            CHECK(response.empty());
        }

        SECTION("Query point grouped by tag")
        {
            const auto name = measurement("grouped");
            db->write(Point{name}.addField("value", 20).addTag("type", "sp"));

            const auto response = db->query(std::format(R"(select * from "{}" group by type)", name));
            REQUIRE(response.size() == 1);
            CHECK(response[0].getTags() == Point::TagSet{{"type", "sp"}});
        }

        SECTION("Query point throws on invalid query")
        {
            CHECK_THROWS_AS(db->query("select* from_INVALID"), InfluxDBException);
        }

        SECTION("Query points")
        {
            const auto name = measurement("points");
            const auto first = toNanoseconds(1s);
            db->write({Point{name}.addField("n", 0).setTimestamp(first),
                       Point{name}.addField("n", 1).setTimestamp(first + 1ns),
                       Point{name}.addField("n", 2).setTimestamp(first + 2ns)});

            const auto response = db->query(std::format(R"(select * from "{}" order by time asc)", name));
            REQUIRE(response.size() == 3);

            for (std::size_t i = 0; i < response.size(); ++i)
            {
                CAPTURE(i);
                CHECK(response[i].getName() == name);
                CHECK(response[i].getTags().empty());
                const auto& fields = response[i].getFields();
                REQUIRE(fields.size() == 1);
                CHECK(fields[0].first == "n");
                checkField(response[i], "n", static_cast<std::int64_t>(i));
            }
        }

        SECTION("Query normalizes small unsigned field values")
        {
            const auto name = measurement("unsigned_small");
            constexpr std::uint32_t value{4'294'967'295};
            db->write(Point{name}.addField("value", value));

            const auto response = db->query(std::format(R"(select * from "{}")", name));
            REQUIRE(response.size() == 1);
            checkField(response[0], "value", static_cast<std::int64_t>(value));
        }

        SECTION("Query preserves large integer field values")
        {
            const auto name = measurement("big_int");
            constexpr std::int64_t largeInteger{9007199254740993};
            db->write(Point{name}.addField("big", largeInteger));

            const auto response = db->query(std::format(R"(select * from "{}")", name));
            REQUIRE(response.size() == 1);
            checkField(response[0], "big", largeInteger);
        }

        SECTION("Query preserves double field values")
        {
            const auto name = measurement("doubles");
            constexpr auto tiny{1e-300};
            constexpr auto ordinary{0.1};
            constexpr auto large{std::numeric_limits<double>::max()};
            db->write(Point{name}
                          .addField("tiny", tiny)
                          .addField("ordinary", ordinary)
                          .addField("large", large));

            const auto response = db->query(std::format(R"(select * from "{}")", name));
            REQUIRE(response.size() == 1);
            checkDoubleField(response[0], "tiny", tiny);
            checkDoubleField(response[0], "ordinary", ordinary);
            checkDoubleField(response[0], "large", large);
        }

        SECTION("Query preserves float field values")
        {
            const auto name = measurement("floats");
            constexpr auto value{3.141592f};
            db->write(Point{name}.addField("value", value));

            const auto response = db->query(std::format(R"(select * from "{}" where value=3.141592)", name));
            REQUIRE(response.size() == 1);

            const auto* field = findField(response[0], "value");
            REQUIRE(field != nullptr);
            REQUIRE(std::holds_alternative<double>(*field));
            CHECK_THAT(std::get<double>(*field), WithinULP(double{3.141592}, 0));
            CHECK(static_cast<float>(std::get<double>(*field)) == value);
        }
    }

    TEST_CASE("Batch write", "[SystemTest]")
    {
        auto db = systemTestServer().connect();

        SECTION("Write as batch doesn't send if batch size not reached")
        {
            const auto name = measurement("batch_wait");
            db->batchOf(3);
            db->write({Point{name}.addField("n", 0), Point{name}.addField("n", 1)});
            CHECK(countPoints(*db, name) == 0);
        }

        SECTION("Write as batch sends if batch size reached")
        {
            const auto name = measurement("batch_full");
            db->batchOf(2);
            db->write({Point{name}.addField("n", 1),
                       Point{name}.addField("n", 2),
                       Point{name}.addField("n", -1)});
            CHECK(countPoints(*db, name) == 2);
        }

        SECTION("Write as batch sends if on flush")
        {
            const auto name = measurement("batch_flush");
            db->batchOf(200);
            db->write({Point{name}.addField("n", 1),
                       Point{name}.addField("n", 2),
                       Point{name}.addField("n", -1)});
            CHECK(countPoints(*db, name) == 0);

            db->flushBatch();
            CHECK(countPoints(*db, name) == 3);
        }
    }

    TEST_CASE("Timestamp precision", "[SystemTest]")
    {
        constexpr auto t0{toNanoseconds(12'345us)};
        constexpr auto t1{toNanoseconds(67'345ms)};

        auto writePoints = [t0, t1](const std::string& name)
        {
            auto db = systemTestServer().connect();
            db->write(Point{name}.addField("unit", "ns").setTimestamp(t0));
            db->setTimePrecision(TimePrecision::MilliSeconds);
            db->write(Point{name}.addField("unit", "ms").setTimestamp(t1));
        };

        SECTION("Write with precision")
        {
            const auto name = measurement("precision_write");
            writePoints(name);
            CHECK(countPoints(*systemTestServer().connect(), name) == 2);
        }

        SECTION("Query with precision")
        {
            const auto name = measurement("precision_query");
            writePoints(name);

            const auto response = systemTestServer().connect()->query(std::format(R"(select * from "{}" order by time asc)", name));
            REQUIRE(response.size() == 2);
            CHECK(response[0].getTimestamp().time_since_epoch() == t0.time_since_epoch());
            CHECK(response[1].getTimestamp().time_since_epoch() == t1.time_since_epoch());
        }
    }

    TEST_CASE("String element escaping", "[SystemTest]")
    {
        SECTION("Write point with escaped string elements")
        {
            const auto name = measurement("esc, measurement");
            const std::string tagKey{"esc,= tag"};
            const std::string fieldKey{"esc,= field"};
            auto db = systemTestServer().connect();

            db->write(Point{name}.addTag(tagKey, "esc,= value").addField(fieldKey, R"(esc"\value)"));
            CHECK(countPoints(*db, name) == 1);
        }

        SECTION("Queried point string elements should be unescaped")
        {
            const auto name = measurement("esc_query, measurement");
            const std::string tagKey{"esc,= tag"};
            const std::string tagValue{"esc,= value"};
            const std::string fieldKey{"esc,= field"};
            const std::string fieldValue{R"(esc"\value)"};
            auto db = systemTestServer().connect();

            db->write(Point{name}.addTag(tagKey, tagValue).addField(fieldKey, fieldValue));

            const auto response = db->query(std::format(R"(select * from "{}")", name));
            REQUIRE(response.size() == 1);

            const Point& point = response[0];
            CAPTURE(point.getName(), name);
            CHECK(point.getName() == name);

            const auto& fields = point.getFields();
            REQUIRE(fields.size() == 2);
            checkField(point, tagKey, tagValue);
            checkField(point, fieldKey, fieldValue);
            CHECK(point.getTags().empty());
        }

        SECTION("Write point with backslashes")
        {
            const auto name = measurement("backslash");
            const std::string fieldKey{R"(field_k\ey)"};
            const std::string fieldValue{"value\\with \\ backslash and \"quote\""};
            const std::string tagKey{R"(tag_k\ey)"};
            const std::string tagValue{R"(tag_value\with\backslash)"};
            auto db = systemTestServer().connect();

            db->write(Point{name}.addField(fieldKey, fieldValue).addTag(tagKey, tagValue));
            CHECK(countPoints(*db, name) == 1);

            const auto response = db->query(std::format(R"(select * from "{}")", name));
            REQUIRE(response.size() == 1);
            checkField(response[0], fieldKey, fieldValue);

            const auto tagsResponse = db->query(std::format(R"(select * from "{}" group by *)", name));
            REQUIRE(tagsResponse.size() == 1);
            const auto tag = findTag(tagsResponse[0], tagKey);
            REQUIRE(tag.has_value());
            CHECK(*tag == tagValue);
        }

        SECTION("Write point with a measurement backslash")
        {
            const auto name = measurement(R"(meas\ure)");
            auto db = systemTestServer().connect();
            db->write(Point{name}.addField("f", 1));

            const auto response = db->query("show measurements");
            const auto found = std::ranges::find_if(response, [&name](const Point& point)
                                                    { return requireField<std::string>(point, "name") == name; });
            CHECK(found != response.end());
        }

        SECTION("Write point with newline is rejected")
        {
            auto db = systemTestServer().connect();
            CHECK_THROWS_AS(db->write(Point{"x"}.addField("value", "line\nbreak")), InfluxDBException);
            CHECK_THROWS_AS(db->write(Point{"x"}.addField("value", "carriage\rreturn")), InfluxDBException);
        }
    }

    TEST_CASE("Write to missing database", "[SystemTest]")
    {
        auto db = systemTestServer().connect(uniqueName("missing_write"));
        CHECK_THROWS_AS(db->write(Point{"test"}.addField("value", 10)), InfluxDBException);
    }

    TEST_CASE("Write to unreachable host", "[SystemTest]")
    {
        auto builder = InfluxDBBuilder::http(makeDatabaseUrl(ServerEndpoint{"non_existing_host", 1234, "not_existing_db"}));
        auto db = builder.setTimeout(2s).connect();
        CHECK_THROWS_AS(db->write(Point{"test"}.addField("value", 10)), InfluxDBException);
    }

    TEST_CASE("Token authentication", "[SystemTest][TokenAuth]")
    {
        auto& server = systemTestServer();
        if (server.config().api != ServerApi::V2)
        {
            SKIP("Token authentication is an InfluxDB 2.x feature");
        }
        auto writeSentinel = [&server](const std::string& name)
        {
            auto db = server.connect();
            db->write(Point{name}.addField("value", 1));
            REQUIRE(countPoints(*db, name) == 1);
        };

        SECTION("Unauthenticated request fails")
        {
            const auto name = measurement("auth_unauthenticated");
            writeSentinel(name);

            auto builder = InfluxDBBuilder::http(makeDatabaseUrl(configuredEndpoint(server.runDatabaseName())));
            auto db = builder.setTimeout(defaultTimeout).connect();
            CHECK_THROWS_AS(db->query(std::format(R"(select * from "{}")", name)), InfluxDBException);
            CHECK_THROWS_AS(db->write(Point{name}.addField("value", 2)), InfluxDBException);
        }

        SECTION("Valid token is accepted")
        {
            const auto name = measurement("auth_valid");
            writeSentinel(name);

            auto db = server.connect();
            CHECK(countPoints(*db, name) == 1);

            auto factory = server.connectThroughFactory();
            CHECK(countPoints(*factory, name) == 1);
        }

        SECTION("Invalid token is rejected")
        {
            const auto name = measurement("auth_invalid");
            writeSentinel(name);

            auto builder = InfluxDBBuilder::http(makeDatabaseUrl(configuredEndpoint(server.runDatabaseName())));
            builder.setAuthToken("invalid-token");
            auto db = builder.setTimeout(defaultTimeout).connect();
            CHECK_THROWS_AS(countPoints(*db, name), InfluxDBException);
        }
    }
}
