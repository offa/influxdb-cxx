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
#include "InfluxDB/InfluxDBBuilder.h"
#include "InfluxDB/InfluxDBException.h"
#include <algorithm>

namespace influxdb::test
{
    namespace
    {
        std::size_t querySize(influxdb::InfluxDB& db, const std::string& measurement, const std::string& tag)
        {
            // Quote the measurement name to avoid escaped characters being incorrectly interpreted
            return db.query(R"(select * from ")" + measurement + R"(" where type=')" + tag + "'").size();
        }

        std::size_t querySize(influxdb::InfluxDB& db, const std::string& tag)
        {
            return querySize(db, "x", tag);
        }
    }

    TEST_CASE("Connection configuration", "[InfluxDBST]")
    {
        using namespace Catch::Matchers;

        SECTION("Connect through factory")
        {
            auto db = InfluxDBFactory::Get("http://" + getHostFromEnv() + ":8086?db=ignore");
            const auto response = db->execute("show databases");
            CHECK(response.empty() == false);
        }

        SECTION("Connect through builder")
        {
            auto db = InfluxDBBuilder::http("http://" + getHostFromEnv() + ":8086?db=ignore")
                          .setTimeout(std::chrono::seconds{5})
                          .connect();
            const auto response = db->execute("show databases");
            CHECK(response.empty() == false);
        }
    }

    TEST_CASE("InfluxDB system test", "[InfluxDBST]")
    {
        using namespace Catch::Matchers;

        auto db = configure("st_db");

        SECTION("Ping up and running instance")
        {
            CHECK(db->ping());
        }

        SECTION("Ping nonexistent instance")
        {
            auto nonexistent = InfluxDBBuilder::http("http://not-existing-instance:8086?db=ignore")
                                   .setTimeout(std::chrono::seconds{2})
                                   .connect();
            CHECK_FALSE(nonexistent->ping());
        }

        SECTION("Database does not exist")
        {
            const auto response = db->execute("show databases");
            CHECK_THAT(response, !ContainsSubstring(R"(["st_db"])"));
        }

        SECTION("Query on non existing database returns empty")
        {
            CHECK_THROWS_AS(db->query("select * from st_db").empty(), InfluxDBException);
        }

        SECTION("Create database if not existing")
        {
            db->createDatabaseIfNotExists();
            CHECK_THAT(db->execute("show databases"), ContainsSubstring(R"(["st_db"])"));
        }

        SECTION("Create database if not existing does nothing on existing database")
        {
            db->createDatabaseIfNotExists();
        }

        SECTION("Created database is empty")
        {
            CHECK(db->query("select * from st_db").empty());
        }

        SECTION("Write point")
        {
            CHECK(querySize(*db, "sp") == 0);
            db->write(Point{"x"}.addField("value", 20).addTag("type", "sp"));
            CHECK(querySize(*db, "sp") == 1);
        }

        SECTION("Query point")
        {
            const auto response = db->query("select * from x");
            CHECK(response.size() == 1);
            CHECK(response[0].getName() == "x");
            CHECK(response[0].getFields() == R"(type="sp",value=20i)");
            CHECK(response[0].getTags() == "");
        }

        SECTION("Query point with no matches")
        {
            const auto response = db->query("select * from nothing_to_find");
            CHECK(response.empty());
        }

        SECTION("Query point grouped by tag")
        {
            const auto response = db->query("select * from x group by type");
            CHECK(response.size() == 1);
            CHECK(response[0].getTags() == "type=sp");
        }

        SECTION("Query point throws on invalid query")
        {
            CHECK_THROWS_AS(db->query("select* from_INVALID"), InfluxDBException);
        }

        SECTION("Write multiple points")
        {
            CHECK(querySize(*db, "mp") == 0);
            db->write(Point{"x"}.addField("n", 0).addTag("type", "mp"));
            CHECK(querySize(*db, "mp") == 1);
            db->write(Point{"x"}.addField("n", 1).addTag("type", "mp"));
            CHECK(querySize(*db, "mp") == 2);
            db->write(Point{"x"}.addField("n", 2).addTag("type", "mp"));
            CHECK(querySize(*db, "mp") == 3);
            db->write(Point{"x"}.addField("n", 2).addTag("type", "mp"));
            CHECK(querySize(*db, "mp") == 4);
        }

        SECTION("Write multiple points by container")
        {
            CHECK(querySize(*db, "mpc") == 0);

            db->write({Point{"x"}.addField("n", 0).addTag("type", "mpc"),
                       Point{"x"}.addField("n", 1).addTag("type", "mpc"),
                       Point{"x"}.addField("n", 2).addTag("type", "mpc")});

            CHECK(querySize(*db, "mpc") == 3);
        }

        SECTION("Query points")
        {
            const auto response = db->query(R"(select * from x where type='mpc')");
            CHECK(response.size() == 3);
            CHECK(response[0].getName() == "x");
            CHECK(response[0].getFields() == R"(n=0i,type="mpc")");
            CHECK(response[1].getName() == "x");
            CHECK(response[1].getFields() == R"(n=1i,type="mpc")");
            CHECK(response[2].getName() == "x");
            CHECK(response[2].getFields() == R"(n=2i,type="mpc")");
        }

        SECTION("Query preserves large integer field values")
        {
            constexpr auto largeInteger{9007199254740993LL};
            db->write(Point{"big_int"}.addField("big", largeInteger).addTag("type", "bigint"));

            const auto response = db->query(R"(select * from big_int where type='bigint')");
            REQUIRE(response.size() == 1);

            const auto& fields = response[0].getFieldSet();
            const auto itr = std::find_if(fields.cbegin(), fields.cend(),
                                          [](const auto& field)
                                          { return field.first == "big"; });
            REQUIRE(itr != fields.cend());
            CHECK(std::get<long long int>(itr->second) == largeInteger);
        }

        SECTION("Write as batch doesn't send if batch size not reached")
        {
            db->batchOf(3);

            CHECK(querySize(*db, "bpns") == 0);
            db->write({Point{"x"}.addField("n", 0).addTag("type", "bpns"),
                       Point{"x"}.addField("n", 1).addTag("type", "bpns")});
            CHECK(querySize(*db, "bpns") == 0);
        }

        SECTION("Write as batch sends if batch size reached")
        {
            db->batchOf(2);

            CHECK(querySize(*db, "bp") == 0);
            db->write({Point{"x"}.addField("n", 1).addTag("type", "bp"),
                       Point{"x"}.addField("n", 2).addTag("type", "bp"),
                       Point{"x"}.addField("n", -1).addTag("type", "bp")});
            CHECK(querySize(*db, "bp") == 2);
        }

        SECTION("Write as batch sends if on flush")
        {
            db->batchOf(200);

            CHECK(querySize(*db, "bpf") == 0);
            db->write({Point{"x"}.addField("n", 1).addTag("type", "bpf"),
                       Point{"x"}.addField("n", 2).addTag("type", "bpf"),
                       Point{"x"}.addField("n", -1).addTag("type", "bpf")});
            CHECK(querySize(*db, "bpf") == 0);
            db->flushBatch();
            CHECK(querySize(*db, "bpf") == 3);
        }

        SECTION("Write with precision")
        {
            CHECK(querySize(*db, "t", "prec") == 0);
            db->write(Point{"t"}.addField("unit", "ns").addTag("type", "prec").setTimestamp(std::chrono::time_point<std::chrono::system_clock>{std::chrono::microseconds{12345}}));
            db->setTimePrecision(TimePrecision::MilliSeconds);
            db->write(Point{"t"}.addField("unit", "ms").addTag("type", "prec").setTimestamp(std::chrono::time_point<std::chrono::system_clock>{std::chrono::milliseconds{67345}}));
            CHECK(querySize(*db, "t", "prec") == 2);
        }

        SECTION("Query with precision")
        {
            db->setTimePrecision(TimePrecision::MilliSeconds);
            const auto response = db->query(R"(select * from t where type='prec' order by time asc)");
            constexpr std::chrono::time_point<std::chrono::system_clock> t0{std::chrono::microseconds{12345}};
            constexpr std::chrono::time_point<std::chrono::system_clock> t1{std::chrono::milliseconds{67345}};

            CHECK(response.size() <= 2);
            CHECK(response[0].getTimestamp().time_since_epoch() == t0.time_since_epoch());
            CHECK(response[1].getTimestamp().time_since_epoch() == t1.time_since_epoch());
        }

        SECTION("Write of invalid line protocol throws")
        {
            CHECK_THROWS_AS(db->write(Point{"test,this=is ,,====,, invalid"}), InfluxDBException);
        }

        SECTION("Write to unreachable host throws")
        {
            auto invalidDb = influxdb::InfluxDBFactory::Get("http://non_existing_host:1234?db=not_existing_db");
            CHECK_THROWS_AS(invalidDb->write(Point{"test"}.addField("value", 10)), InfluxDBException);
        }

        SECTION("Write to nonexistent database throws")
        {
            auto invalidDb = configure("not_existing_db");
            CHECK_THROWS_AS(invalidDb->write(Point{"test"}.addField("value", 10)), InfluxDBException);
        }

        SECTION("Cleanup")
        {
            db->execute("drop database st_db");
        }
    }

    TEST_CASE("String Element Escaping", "[InfluxDBST]")
    {
        using namespace Catch::Matchers;

        const std::string dbName{"st_escaped_db"};
        const std::string pointType{"escaped"};
        auto db = configure(dbName);

        // String elements which need to be escaped in line protocol
        const std::string unescapedMeasurementName{"esc, measurement"};
        const std::string unescapedTagKey{"esc,= tag"};
        const std::string unescapedTagValue{"esc,= value"};
        const std::string unescapedFieldKey{"esc,= field"};
        const std::string unescapedFieldValue{R"(esc"\value)"};

        SECTION("Create test database")
        {
            db->createDatabaseIfNotExists();
            CHECK_THAT(db->execute("show databases"), ContainsSubstring(dbName));
        }

        SECTION("Write point with escaped string elements")
        {
            db->createDatabaseIfNotExists();
            CHECK(querySize(*db, unescapedMeasurementName, pointType) == 0);
            db->write(Point{unescapedMeasurementName}.addTag(unescapedTagKey, unescapedTagValue).addField(unescapedFieldKey, unescapedFieldValue).addTag("type", pointType));
            CHECK(querySize(*db, unescapedMeasurementName, pointType) == 1);
        }

        SECTION("Queried point string elements should be unescaped")
        {
            const auto response{db->query(R"(select * from ")" + unescapedMeasurementName + R"(" where type=')" + pointType + "'")};
            CHECK(response.size() == 1);

            const Point& point{response.at(0)};

            // Measurement
            CHECK(point.getName() == unescapedMeasurementName);

            // Fields
            const auto& fields{point.getFieldSet()};
            REQUIRE(fields.size() == 3);
            // Should contain the unescaped field key and value
            CHECK(fields.end() != std::find(fields.begin(), fields.end(), Point::FieldSet::value_type{unescapedTagKey, unescapedTagValue}));
            CHECK(fields.end() != std::find(fields.begin(), fields.end(), Point::FieldSet::value_type{"type", "escaped"}));
            // Queried string values actually end up in the fields (see queryImpl)
            CHECK(fields.end() != std::find(fields.begin(), fields.end(), Point::FieldSet::value_type{unescapedFieldKey, unescapedFieldValue}));

            // String tags are put in the fields (see above)
            CHECK(point.getTagSet().size() == 0);
        }

        SECTION("Cleanup")
        {
            db->execute("drop database " + dbName);
        }
    }

}
