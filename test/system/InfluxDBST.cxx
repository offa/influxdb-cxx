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

#include "SystemTest.h"
#include "InfluxDB/InfluxDBException.h"
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <format>
#include <limits>
#include <string>
#include <string_view>
#include <variant>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

namespace influxdb::test
{
    using Catch::Matchers::ContainsSubstring;
    using Catch::Matchers::WithinULP;

    namespace
    {
        using namespace std::chrono_literals;

        constexpr std::chrono::sys_time<std::chrono::nanoseconds> toNanoseconds(std::chrono::nanoseconds duration)
        {
            return std::chrono::sys_time<std::chrono::nanoseconds>{duration};
        }

        template <class T>
        void checkField(const Point::FieldSet& fields, std::size_t index, std::string_view key, const T& expected)
        {
            REQUIRE(index < fields.size());
            CHECK(fields[index].first == key);
            REQUIRE(std::holds_alternative<T>(fields[index].second));
            CHECK(std::get<T>(fields[index].second) == expected);
        }

        std::size_t countPoints(influxdb::InfluxDB& db, const std::string& measurement, const std::string& tag)
        {
            return db.query(std::format(R"(select * from "{}" where type='{}')", measurement, tag)).size();
        }

        std::size_t countPointsByTag(influxdb::InfluxDB& db, const std::string& tag)
        {
            return countPoints(db, "x", tag);
        }
    }

    TEST_CASE("Connection configuration", "[InfluxDBST]")
    {
        SECTION("Connect through factory")
        {
            auto db = InfluxDBFactory::Get(makeDatabaseUrl("st_db_config"));
            const auto response = db->execute("show databases");
            CHECK_FALSE(response.empty());
        }

        SECTION("Connect through builder")
        {
            auto db = makeClient("st_db_config");
            const auto response = db->execute("show databases");
            CHECK_FALSE(response.empty());
        }
    }

    TEST_CASE("Ping", "[InfluxDBST]")
    {
        SECTION("Ping up and running instance")
        {
            auto db = makeClient("st_db_ping");
            CHECK(db->ping());
        }

        SECTION("Ping nonexistent instance")
        {
            auto nonexistent = makeDbAt("not-existing-instance", 8086, "ignore", std::chrono::seconds{2});
            CHECK_FALSE(nonexistent->ping());
        }
    }

    TEST_CASE("Query on missing database", "[InfluxDBST]")
    {
        auto db = makeDatabaseFixture("st_db_missing_query");
        db.drop();

        SECTION("Database does not exist")
        {
            const auto response = db->execute("show databases");
            CHECK_THAT(response, !ContainsSubstring(R"(["st_db_missing_query"])"));
        }

        SECTION("Query on non existing database throws")
        {
            CHECK_THROWS_AS(db->query("select * from x"), InfluxDBException);
        }

        SECTION("Execute on non existing database throws")
        {
            CHECK_THROWS_AS(db->execute("select * from x"), InfluxDBException);
        }
    }

    TEST_CASE("Database creation", "[InfluxDBST]")
    {
        auto db = makeDatabaseFixture("st_db_create");

        SECTION("Create database if not existing")
        {
            db.drop();
            CHECK_THAT(db->execute("show databases"), !ContainsSubstring(R"(["st_db_create"])"));

            db->createDatabaseIfNotExists();
            CHECK_THAT(db->execute("show databases"), ContainsSubstring(R"(["st_db_create"])"));
        }

        SECTION("Create database if not existing does nothing on existing database")
        {
            db.reset();
            db->write(Point{"sentinel"}.addField("value", 1).addTag("type", "idempotence"));
            const auto before = countPoints(*db, "sentinel", "idempotence");
            REQUIRE(before == 1);

            db->createDatabaseIfNotExists();

            const auto after = countPoints(*db, "sentinel", "idempotence");
            CAPTURE(before, after);
            CHECK(after == before);
            CHECK_THAT(db->execute("show databases"), ContainsSubstring(R"(["st_db_create"])"));
        }

        SECTION("Created database is empty")
        {
            db.reset();
            CHECK(db->query("select * from st_db").empty());
        }
    }

    TEST_CASE("Write point", "[InfluxDBST]")
    {
        auto db = makeDatabaseFixture("st_db_write_point");

        SECTION("Write point")
        {
            db.reset();
            CHECK(countPointsByTag(*db, "sp") == 0);

            db->write(Point{"x"}.addField("value", 20).addTag("type", "sp"));
            CHECK(countPointsByTag(*db, "sp") == 1);
        }

        SECTION("Write multiple points")
        {
            db.reset();
            CHECK(countPointsByTag(*db, "mp") == 0);

            db->write(Point{"x"}.addField("n", 0).addTag("type", "mp"));
            CHECK(countPointsByTag(*db, "mp") == 1);
            db->write(Point{"x"}.addField("n", 1).addTag("type", "mp"));
            CHECK(countPointsByTag(*db, "mp") == 2);
            db->write(Point{"x"}.addField("n", 2).addTag("type", "mp"));
            CHECK(countPointsByTag(*db, "mp") == 3);
            db->write(Point{"x"}.addField("n", 2).addTag("type", "mp"));
            CHECK(countPointsByTag(*db, "mp") == 4);
        }

        SECTION("Write multiple points by container")
        {
            db.reset();
            CHECK(countPointsByTag(*db, "mpc") == 0);

            db->write({Point{"x"}.addField("n", 0).addTag("type", "mpc"),
                       Point{"x"}.addField("n", 1).addTag("type", "mpc"),
                       Point{"x"}.addField("n", 2).addTag("type", "mpc")});

            CHECK(countPointsByTag(*db, "mpc") == 3);
        }

        SECTION("Write of invalid line protocol throws")
        {
            db.reset();
            CHECK_THROWS_AS(db->write(Point{"test,this=is ,,====,, invalid"}), InfluxDBException);
        }
    }

    TEST_CASE("Query points", "[InfluxDBST]")
    {
        auto db = makeDatabaseFixture("st_db_query_points");

        SECTION("Query point")
        {
            db.reset();
            db->write(Point{"x"}.addField("value", 20).addTag("type", "sp"));

            const auto response = db->query("select * from x");
            REQUIRE(response.size() == 1);

            const auto& fields = response[0].getFields();
            CHECK(response[0].getName() == "x");
            REQUIRE(fields.size() == 2);
            checkField(fields, 0, "type", std::string{"sp"});
            checkField(fields, 1, "value", 20LL);
            CHECK(response[0].getTags().empty());
        }

        SECTION("Query point with no matches")
        {
            db.reset();
            const auto response = db->query("select * from nothing_to_find");
            CHECK(response.empty());
        }

        SECTION("Query point grouped by tag")
        {
            db.reset();
            db->write(Point{"x"}.addField("value", 20).addTag("type", "sp"));

            const auto response = db->query("select * from x group by type");
            REQUIRE(response.size() == 1);

            CHECK(response[0].getTags() == Point::TagSet{{"type", "sp"}});
        }

        SECTION("Query point throws on invalid query")
        {
            db.reset();
            CHECK_THROWS_AS(db->query("select* from_INVALID"), InfluxDBException);
        }

        SECTION("Query points")
        {
            db.reset();
            db->write({Point{"x"}.addField("n", 0).addTag("type", "mpc"),
                       Point{"x"}.addField("n", 1).addTag("type", "mpc"),
                       Point{"x"}.addField("n", 2).addTag("type", "mpc")});

            const auto response = db->query(R"(select * from x where type='mpc')");
            REQUIRE(response.size() == 3);

            for (const auto& point : response)
            {
                CHECK(point.getName() == "x");
                CHECK(point.getTags().empty());
            }

            const auto& fields0 = response[0].getFields();
            const auto& fields1 = response[1].getFields();
            const auto& fields2 = response[2].getFields();
            REQUIRE(fields0.size() == 2);
            REQUIRE(fields1.size() == 2);
            REQUIRE(fields2.size() == 2);
            checkField(fields0, 0, "n", 0LL);
            checkField(fields0, 1, "type", std::string{"mpc"});
            checkField(fields1, 0, "n", 1LL);
            checkField(fields1, 1, "type", std::string{"mpc"});
            checkField(fields2, 0, "n", 2LL);
            checkField(fields2, 1, "type", std::string{"mpc"});
        }

        SECTION("Query preserves large integer field values")
        {
            db.reset();
            constexpr auto largeInteger{9007199254740993LL};
            db->write(Point{"big_int"}.addField("big", largeInteger).addTag("type", "bigint"));

            const auto response = db->query(R"(select * from big_int where type='bigint')");
            REQUIRE(response.size() == 1);

            const auto& fields = response[0].getFields();
            const auto itr = std::ranges::find_if(fields,
                                                  [](const auto& field)
                                                  { return field.first == "big"; });
            REQUIRE(itr != fields.cend());
            REQUIRE(std::holds_alternative<long long int>(itr->second));
            CHECK(std::get<long long int>(itr->second) == largeInteger);
        }

        SECTION("Query preserves double field values")
        {
            db.reset();
            constexpr auto tiny{1e-300};
            constexpr auto ordinary{0.1};
            constexpr auto large{std::numeric_limits<double>::max()};
            db->write(Point{"doubles"}
                          .addField("tiny", tiny)
                          .addField("ordinary", ordinary)
                          .addField("large", large)
                          .addTag("type", "double"));

            const auto response = db->query(R"(select * from doubles where type='double')");
            REQUIRE(response.size() == 1);

            const auto& fields = response[0].getFields();
            const auto findField = [&fields](std::string_view name) -> const Point::FieldValue*
            {
                const auto itr = std::ranges::find_if(fields,
                                                      [name](const auto& field)
                                                      { return field.first == name; });
                return itr == fields.cend() ? nullptr : &itr->second;
            };

            const auto* tinyField = findField("tiny");
            REQUIRE(tinyField != nullptr);
            REQUIRE(std::holds_alternative<double>(*tinyField));
            CHECK_THAT(std::get<double>(*tinyField), WithinULP(tiny, 0));

            const auto* ordinaryField = findField("ordinary");
            REQUIRE(ordinaryField != nullptr);
            REQUIRE(std::holds_alternative<double>(*ordinaryField));
            CHECK_THAT(std::get<double>(*ordinaryField), WithinULP(ordinary, 0));

            const auto* largeField = findField("large");
            REQUIRE(largeField != nullptr);
            REQUIRE(std::holds_alternative<double>(*largeField));
            CHECK_THAT(std::get<double>(*largeField), WithinULP(large, 0));
        }

        SECTION("Query preserves float field values")
        {
            db.reset();
            constexpr auto value{3.141592f};
            db->write(Point{"floats"}
                          .addField("value", value)
                          .addTag("type", "float"));
            const auto response = db->query(R"(select * from floats where type='float' and value=3.141592)");
            REQUIRE(response.size() == 1);

            const auto& fields = response[0].getFields();
            const auto itr = std::ranges::find_if(fields,
                                                  [](const auto& field)
                                                  { return field.first == "value"; });
            REQUIRE(itr != fields.cend());
            REQUIRE(std::holds_alternative<double>(itr->second));
            CHECK_THAT(std::get<double>(itr->second), WithinULP(double{3.141592}, 0));
            CHECK(static_cast<float>(std::get<double>(itr->second)) == value);
        }
    }

    TEST_CASE("Batch write", "[InfluxDBST]")
    {
        auto db = makeDatabaseFixture("st_db_batch");

        SECTION("Write as batch doesn't send if batch size not reached")
        {
            db.reset();
            db->batchOf(3);

            CHECK(countPointsByTag(*db, "bpns") == 0);
            db->write({Point{"x"}.addField("n", 0).addTag("type", "bpns"),
                       Point{"x"}.addField("n", 1).addTag("type", "bpns")});
            CHECK(countPointsByTag(*db, "bpns") == 0);
        }

        SECTION("Write as batch sends if batch size reached")
        {
            db.reset();
            db->batchOf(2);

            CHECK(countPointsByTag(*db, "bp") == 0);
            db->write({Point{"x"}.addField("n", 1).addTag("type", "bp"),
                       Point{"x"}.addField("n", 2).addTag("type", "bp"),
                       Point{"x"}.addField("n", -1).addTag("type", "bp")});
            CHECK(countPointsByTag(*db, "bp") == 2);
        }

        SECTION("Write as batch sends if on flush")
        {
            db.reset();
            db->batchOf(200);

            CHECK(countPointsByTag(*db, "bpf") == 0);
            db->write({Point{"x"}.addField("n", 1).addTag("type", "bpf"),
                       Point{"x"}.addField("n", 2).addTag("type", "bpf"),
                       Point{"x"}.addField("n", -1).addTag("type", "bpf")});
            CHECK(countPointsByTag(*db, "bpf") == 0);
            db->flushBatch();
            CHECK(countPointsByTag(*db, "bpf") == 3);
        }
    }

    TEST_CASE("Timestamp precision", "[InfluxDBST]")
    {
        auto db = makeDatabaseFixture("st_db_precision");

        SECTION("Write with precision")
        {
            db.reset();
            CHECK(countPoints(*db, "t", "prec") == 0);
            db->write(Point{"t"}.addField("unit", "ns").addTag("type", "prec").setTimestamp(toNanoseconds(12'345us)));
            db->setTimePrecision(TimePrecision::MilliSeconds);
            db->write(Point{"t"}.addField("unit", "ms").addTag("type", "prec").setTimestamp(toNanoseconds(67'345ms)));
            CHECK(countPoints(*db, "t", "prec") == 2);
        }

        SECTION("Query with precision")
        {
            db.reset();
            db->write(Point{"t"}.addField("unit", "ns").addTag("type", "prec").setTimestamp(toNanoseconds(12'345us)));
            db->setTimePrecision(TimePrecision::MilliSeconds);
            db->write(Point{"t"}.addField("unit", "ms").addTag("type", "prec").setTimestamp(toNanoseconds(67'345ms)));

            const auto response = db->query(R"(select * from t where type='prec' order by time asc)");
            constexpr auto t0{toNanoseconds(12'345us)};
            constexpr auto t1{toNanoseconds(67'345ms)};

            REQUIRE(response.size() == 2);
            CHECK(response[0].getTimestamp().time_since_epoch() == t0.time_since_epoch());
            CHECK(response[1].getTimestamp().time_since_epoch() == t1.time_since_epoch());
        }
    }

    TEST_CASE("String element escaping", "[InfluxDBST]")
    {
        const std::string pointType{"escaped"};
        auto db = makeDatabaseFixture("st_db_escaping");

        // String elements which need to be escaped in line protocol
        const std::string unescapedMeasurementName{"esc, measurement"};
        const std::string unescapedTagKey{"esc,= tag"};
        const std::string unescapedTagValue{"esc,= value"};
        const std::string unescapedFieldKey{"esc,= field"};
        const std::string unescapedFieldValue{R"(esc"\value)"};

        SECTION("Write point with escaped string elements")
        {
            db.reset();
            CHECK(countPoints(*db, unescapedMeasurementName, pointType) == 0);
            db->write(Point{unescapedMeasurementName}.addTag(unescapedTagKey, unescapedTagValue).addField(unescapedFieldKey, unescapedFieldValue).addTag("type", pointType));
            CHECK(countPoints(*db, unescapedMeasurementName, pointType) == 1);
        }

        SECTION("Queried point string elements should be unescaped")
        {
            db.reset();
            db->write(Point{unescapedMeasurementName}.addTag(unescapedTagKey, unescapedTagValue).addField(unescapedFieldKey, unescapedFieldValue).addTag("type", pointType));

            const auto response{db->query(std::format(R"(select * from "{}" where type='{}')", unescapedMeasurementName, pointType))};
            REQUIRE(response.size() == 1);

            const Point& point{response[0]};

            // Measurement
            CAPTURE(point.getName(), unescapedMeasurementName);
            CHECK(point.getName() == unescapedMeasurementName);

            // Fields
            const auto& fields{point.getFields()};
            REQUIRE(fields.size() == 3);
            // Should contain the unescaped field key and value
            CHECK(fields.end() != std::ranges::find(fields, Point::FieldSet::value_type{unescapedTagKey, unescapedTagValue}));
            CHECK(fields.end() != std::ranges::find(fields, Point::FieldSet::value_type{"type", "escaped"}));
            // Queried string values actually end up in the fields (see queryImpl)
            CHECK(fields.end() != std::ranges::find(fields, Point::FieldSet::value_type{unescapedFieldKey, unescapedFieldValue}));

            // String tags are put in the fields (see above)
            CHECK(point.getTags().size() == 0);
        }

        SECTION("Write point with backslashes")
        {
            const std::string type{"escaped-backslash"};
            db.reset();
            CHECK(countPoints(*db, "x", type) == 0);

            const std::string expectedFieldKey{R"(field_k\ey)"};
            const std::string expectedFieldValue{"value\\with \\ backslash and \"quote\""};
            db->write(Point{"x"}
                          .addField(expectedFieldKey, expectedFieldValue)
                          .addTag(R"(tag_k\ey)", R"(tag_value\with\backslash)")
                          .addTag("type", type));
            CHECK(countPoints(*db, "x", type) == 1);

            const auto response = db->query(std::format(R"(select * from x where type='{}')", type));
            REQUIRE(response.size() == 1);

            CAPTURE(expectedFieldKey);
            const auto& fields = response[0].getFields();
            const auto field = std::ranges::find_if(fields,
                                                    [&expectedFieldKey](const auto& entry)
                                                    { return entry.first == expectedFieldKey; });
            REQUIRE(field != fields.end());
            REQUIRE(std::holds_alternative<std::string>(field->second));
            CHECK(std::get<std::string>(field->second) == expectedFieldValue);

            const auto tagsResponse = db->query(std::format(R"(select * from x where type='{}' group by *)", type));
            REQUIRE(tagsResponse.size() == 1);
            const auto& tags = tagsResponse[0].getTags();
            const auto tag = std::ranges::find_if(tags,
                                                  [](const auto& entry)
                                                  { return entry.first == R"(tag_k\ey)"; });
            REQUIRE(tag != tags.end());
            CHECK(tag->second == R"(tag_value\with\backslash)");
        }

        SECTION("Write point with a measurement backslash")
        {
            const std::string expectedMeasurement{R"(meas\ure)"};
            CAPTURE(expectedMeasurement);
            db.reset();
            db->write(Point{expectedMeasurement}
                          .addField("f", 1)
                          .addTag("type", "escaped-backslash-measurement"));

            const auto response = db->query("show measurements");
            const auto measurement = std::ranges::find_if(
                response,
                [&expectedMeasurement](const Point& point)
                {
                    const auto& fields = point.getFields();
                    const auto name = std::ranges::find_if(fields,
                                                           [](const auto& entry)
                                                           { return entry.first == "name"; });
                    return name != fields.end() &&
                           std::holds_alternative<std::string>(name->second) &&
                           std::get<std::string>(name->second) == expectedMeasurement;
                });
            REQUIRE(measurement != response.end());
        }

        SECTION("Write point with newline is rejected")
        {
            CHECK_THROWS_AS(db->write(Point{"x"}.addField("value", "line\nbreak")), InfluxDBException);
            CHECK_THROWS_AS(db->write(Point{"x"}.addField("value", "carriage\rreturn")), InfluxDBException);
        }
    }

    TEST_CASE("Write to missing database", "[InfluxDBST]")
    {
        auto db = makeDatabaseFixture("st_db_missing_write");
        db.drop();
        CHECK_THROWS_AS(db->write(Point{"test"}.addField("value", 10)), InfluxDBException);
    }

    TEST_CASE("Write to unreachable host", "[InfluxDBST]")
    {
        auto db = makeDbAt("non_existing_host", 1234, "not_existing_db", std::chrono::seconds{2});
        CHECK_THROWS_AS(db->write(Point{"test"}.addField("value", 10)), InfluxDBException);
    }
}
