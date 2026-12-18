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

#include "InfluxDB/InfluxDB.h"
#include "InfluxDB/InfluxDBException.h"
#include "mock/TransportMock.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/trompeloeil.hpp>

namespace influxdb::test
{
    namespace
    {
        constexpr std::chrono::time_point<std::chrono::system_clock> ignoreTimestamp(std::chrono::milliseconds(4567));
    }

    TEST_CASE("Ctor throws on nullptr transport", "[InfluxDBTest]")
    {
        CHECK_THROWS_AS(InfluxDB{nullptr}, InfluxDBException);
    }

    TEST_CASE("Write transmits point", "[InfluxDBTest]")
    {
        auto mock = std::make_shared<TransportMock>();
        REQUIRE_CALL(*mock, send("p f0=71i 4567000000"));

        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        db.write(Point{"p"}.addField("f0", 71).setTimestamp(ignoreTimestamp));
    }

    TEST_CASE("Write transmits points", "[InfluxDBTest]")
    {
        auto mock = std::make_shared<TransportMock>();
        REQUIRE_CALL(*mock, send("p0 f0=0i 4567000000\np1 f1=1i 4567000000\np2 f2=2i 4567000000"));

        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        db.write({Point{"p0"}.addField("f0", 0).setTimestamp(ignoreTimestamp),
                  Point{"p1"}.addField("f1", 1).setTimestamp(ignoreTimestamp),
                  Point{"p2"}.addField("f2", 2).setTimestamp(ignoreTimestamp)});
    }

    TEST_CASE("Write empty vector does not send", "[InfluxDBTest]")
    {
        using trompeloeil::_;

        auto mock = std::make_shared<TransportMock>();
        FORBID_CALL(*mock, send(_));

        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        db.write({});
    }

    TEST_CASE("Write empty batch does not send", "[InfluxDBTest]")
    {
        using trompeloeil::_;

        auto mock = std::make_shared<TransportMock>();
        FORBID_CALL(*mock, send(_));

        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        db.batchOf(1);
        db.write({});
        db.flushBatch();
    }

    TEST_CASE("Write adds global tags", "[InfluxDBTest]")
    {
        auto mock = std::make_shared<TransportMock>();
        REQUIRE_CALL(*mock, send(R"(p0,x=1,t\,\=\ =v\,\=\  f0=11i 4567000000)"
                                 "\n"
                                 R"(p1,x=1,t\,\=\ =v\,\=\ ,existing=yes f1=22i 4567000000)"
                                 "\n"
                                 R"(p2,x=1,t\,\=\ =v\,\=\  f2=33i 4567000000)"));
        REQUIRE_CALL(*mock, send(R"(p4,x=1,t\,\=\ =v\,\=\  f3=44i 4567000000)"));
        REQUIRE_CALL(*mock, send(R"(p5,x=1,t\,\=\ =v\,\=\  f4=55i 4567000000)"));

        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        db.addGlobalTag("x", "1");
        // Special characters in global tags and values should be escaped
        db.addGlobalTag("t,= ", "v,= ");
        db.write({Point{"p0"}.addField("f0", 11).setTimestamp(ignoreTimestamp),
                  Point{"p1"}.addField("f1", 22).addTag("existing", "yes").setTimestamp(ignoreTimestamp),
                  Point{"p2"}.addField("f2", 33).setTimestamp(ignoreTimestamp)});
        db.write(Point{"p4"}.addField("f3", 44).setTimestamp(ignoreTimestamp));
        db.batchOf(1);
        db.write(Point{"p5"}.addField("f4", 55).setTimestamp(ignoreTimestamp));
    }

    TEST_CASE("Zero batch size is rejected without enabling batching", "[InfluxDBTest]")
    {
        auto mock = std::make_shared<TransportMock>();
        InfluxDB db{std::make_unique<TransportAdapter>(mock)};

        CHECK_THROWS_AS(db.batchOf(0), InfluxDBException);

        REQUIRE_CALL(*mock, send("x f=1i 4567000000"));
        db.write(Point{"x"}.addField("f", 1).setTimestamp(ignoreTimestamp));
    }

    TEST_CASE("Zero batch size preserves active batching and pending points", "[InfluxDBTest]")
    {
        auto mock = std::make_shared<TransportMock>();
        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        db.batchOf(3);
        db.write(Point{"x"}.addField("f", 1).setTimestamp(ignoreTimestamp));

        CHECK_THROWS_AS(db.batchOf(0), InfluxDBException);
        CHECK(db.batchSize() == 1);

        db.write(Point{"y"}.addField("f", 1).setTimestamp(ignoreTimestamp));
        CHECK(db.batchSize() == 2);

        REQUIRE_CALL(*mock, send("x f=1i 4567000000\ny f=1i 4567000000\nz f=1i 4567000000"));
        db.write(Point{"z"}.addField("f", 1).setTimestamp(ignoreTimestamp));
        CHECK(db.batchSize() == 0);
    }

    TEST_CASE("Write with batch enabled adds point to batch if size not reached", "[InfluxDBTest]")
    {
        using trompeloeil::_;

        auto mock = std::make_shared<TransportMock>();

        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        db.batchOf(3);
        db.write(Point{"x"}.addField("f", 1));

        ALLOW_CALL(*mock, send(_));
        db.flushBatch();
    }

    TEST_CASE("Write with batch enabled writes points if size reached", "[InfluxDBTest]")
    {
        using trompeloeil::_;

        auto mock = std::make_shared<TransportMock>();
        REQUIRE_CALL(*mock, send("x f=1i 4567000000\ny f=1i 4567000000\nz f=1i 4567000000"));

        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        db.batchOf(3);
        db.write(Point{"x"}.addField("f", 1).setTimestamp(ignoreTimestamp));
        db.write({Point{"y"}.addField("f", 1).setTimestamp(ignoreTimestamp),
                  Point{"z"}.addField("f", 1).setTimestamp(ignoreTimestamp),
                  Point{"not-transmitted"}.addField("f", 1).setTimestamp(ignoreTimestamp)});

        ALLOW_CALL(*mock, send(_));
        db.flushBatch();
    }

    TEST_CASE("Flush batch transmits pending points", "[InfluxDBTest]")
    {
        using trompeloeil::_;

        auto mock = std::make_shared<TransportMock>();

        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        db.batchOf(300);
        db.write(Point{"x"}.addField("f", 1).setTimestamp(ignoreTimestamp));
        db.write({Point{"y"}.addField("f", 1).setTimestamp(ignoreTimestamp),
                  Point{"z"}.addField("f", 1).setTimestamp(ignoreTimestamp)});

        REQUIRE_CALL(*mock, send("x f=1i 4567000000\ny f=1i 4567000000\nz f=1i 4567000000"));
        db.flushBatch();
    }

    TEST_CASE("Destructs cleanly with pending batches", "[InfluxDBTest]")
    {
        using trompeloeil::_;

        auto mock = std::make_shared<TransportMock>();

        {
            ALLOW_CALL(*mock, send(_)).THROW(std::runtime_error{"Intentional"});
            InfluxDB db{std::make_unique<TransportAdapter>(mock)};
            db.batchOf(100);
            db.write(Point{"x"}.addField("f", 1).setTimestamp(ignoreTimestamp));
        }
    }

    TEST_CASE("Flush batch does nothing if batch disabled", "[InfluxDBTest]")
    {
        auto mock = std::make_shared<TransportMock>();
        InfluxDB db{std::make_unique<TransportAdapter>(mock)};

        {
            REQUIRE_CALL(*mock, send("x f=1i 4567000000"));
            db.write(Point{"x"}.addField("f", 1).setTimestamp(ignoreTimestamp));
        }

        db.flushBatch();
    }

    TEST_CASE("Clear Batch clears batch", "[InfluxDBTest]")
    {
        auto mock = std::make_shared<TransportMock>();
        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        db.batchOf(10);

        db.write(Point{"x"}.addField("f", 1).setTimestamp(ignoreTimestamp));
        CHECK(db.batchSize() == 1);
        db.clearBatch();
        CHECK(db.batchSize() == 0);
    }

    TEST_CASE("Create database throws if unsupported by transport", "[InfluxDBTest]")
    {
        auto mock = std::make_shared<TransportMock>();
        REQUIRE_CALL(*mock, createDatabase()).THROW(InfluxDBException{"Intentional"});

        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        CHECK_THROWS_AS(db.createDatabaseIfNotExists(), InfluxDBException);
    }

    TEST_CASE("Create database creates database through transport", "[InfluxDBTest]")
    {
        auto mock = std::make_shared<TransportMock>();
        REQUIRE_CALL(*mock, createDatabase());

        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        db.createDatabaseIfNotExists();
    }

    TEST_CASE("Execute executes query", "[InfluxDBTest]")
    {
        const std::string response = "name: databases\nname\n----\n_internal\n";
        auto mock = std::make_shared<TransportMock>();
        REQUIRE_CALL(*mock, execute("show databases")).RETURN(response);

        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        const auto result = db.execute("show databases");
        CHECK(result == response);
    }

    TEST_CASE("Query passes to transport and returns result", "[InfluxDBTest]")
    {
        auto mock = std::make_shared<TransportMock>();
        REQUIRE_CALL(*mock, query("SELECT * from test WHERE host = 'localhost'")).RETURN(R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        {
          "name": "unittest",
          "tags": {"host": "localhost"},
          "columns": ["time", "value"],
          "values": [["2021-01-01T00:11:22.123456789Z", 112233]]
        }
      ]
    }
  ]
}
)");
        InfluxDB db{std::make_unique<TransportAdapter>(mock)};

        const auto result = db.query("SELECT * from test WHERE host = 'localhost'");
        CHECK(result.size() == 1);
    }

    TEST_CASE("Query throws InfluxDBException when transport throws", "[InfluxDBTest]")
    {
        using trompeloeil::_;

        auto mock = std::make_shared<TransportMock>();
        ALLOW_CALL(*mock, query(_)).THROW(InfluxDBException{"Intentional"});

        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        CHECK_THROWS_AS(db.query("select should throw"), InfluxDBException);
    }

    TEST_CASE("Set time precision", "[InfluxDBTest]")
    {
        auto mock = std::make_shared<TransportMock>();
        REQUIRE_CALL(*mock, send("p f=1i 67000"));
        REQUIRE_CALL(*mock, setTimePrecision(TimePrecision::MicroSeconds));

        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        db.setTimePrecision(TimePrecision::MicroSeconds);
        db.write(Point{"p"}.addField("f", 1).setTimestamp(std::chrono::time_point<std::chrono::system_clock>{std::chrono::milliseconds{67}}));
    }

    TEST_CASE("Set time precision keeps local precision when transport throws", "[InfluxDBTest]")
    {
        using trompeloeil::_;

        auto mock = std::make_shared<TransportMock>();
        REQUIRE_CALL(*mock, setTimePrecision(_)).THROW(InfluxDBException{"Intentional"});
        REQUIRE_CALL(*mock, send("p f=1i 4567000000"));

        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        CHECK_THROWS_AS(db.setTimePrecision(TimePrecision::MilliSeconds), InfluxDBException);
        db.write(Point{"p"}.addField("f", 1).setTimestamp(ignoreTimestamp));
    }

    TEST_CASE("Ping instance", "[InfluxDBTest]")
    {
        auto mock = std::make_shared<TransportMock>();
        REQUIRE_CALL(*mock, ping()).RETURN(true);

        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        CHECK(db.ping());
    }

    TEST_CASE("Global tags with empty values are omitted", "[InfluxDBTest]")
    {
        auto mock = std::make_shared<TransportMock>();
        REQUIRE_CALL(*mock, send("p f=1i 4567000000"));

        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        db.addGlobalTag("ignored", "");
        db.addGlobalTag("", "");
        db.write(Point{"p"}.addField("f", 1).setTimestamp(ignoreTimestamp));
    }

    TEST_CASE("Global tag with empty key and non-empty value is rejected", "[InfluxDBTest]")
    {
        auto mock = std::make_shared<TransportMock>();
        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        CHECK_THROWS_AS(db.addGlobalTag("", "value"), InfluxDBException);
    }

    TEST_CASE("Invalid global tag is rejected without changing existing tags", "[InfluxDBTest]")
    {
        auto mock = std::make_shared<TransportMock>();
        REQUIRE_CALL(*mock, send("p,good=1,after=failure f=1i 4567000000"));

        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        db.addGlobalTag("good", "1");
        CHECK_THROWS_AS(db.addGlobalTag("bad\nkey", "value"), InfluxDBException);
        CHECK_THROWS_AS(db.addGlobalTag("bad\rkey", "value"), InfluxDBException);
        CHECK_THROWS_AS(db.addGlobalTag("bad", "value\nwith newline"), InfluxDBException);
        CHECK_THROWS_AS(db.addGlobalTag("bad", "value\rwith carriage return"), InfluxDBException);
        db.addGlobalTag("after", "failure");
        db.write(Point{"p"}.addField("f", 1).setTimestamp(ignoreTimestamp));
    }

    TEST_CASE("Global tags preserve ordinary backslashes and reject ambiguous ones", "[InfluxDBTest]")
    {
        auto mock = std::make_shared<TransportMock>();
        REQUIRE_CALL(*mock, send(R"(p,safe\name=safe\value f=1i 4567000000)"));

        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        db.addGlobalTag(R"(safe\name)", R"(safe\value)");
        CHECK_THROWS_AS(db.addGlobalTag("trailing", R"(value\)"), InfluxDBException);
        CHECK_THROWS_AS(db.addGlobalTag("spaced", R"(before\ space)"), InfluxDBException);
        db.write(Point{"p"}.addField("f", 1).setTimestamp(ignoreTimestamp));
    }

    TEST_CASE("Write rejects invalid point without transmitting", "[InfluxDBTest]")
    {
        using trompeloeil::_;

        auto mock = std::make_shared<TransportMock>();
        FORBID_CALL(*mock, send(_));

        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        CHECK_THROWS_AS(db.write(Point{"p"}.addField("f", "bad\nvalue").setTimestamp(ignoreTimestamp)), InfluxDBException);
    }

    TEST_CASE("Vector write rejects an invalid later point without transmitting", "[InfluxDBTest]")
    {
        using trompeloeil::_;

        auto mock = std::make_shared<TransportMock>();
        FORBID_CALL(*mock, send(_));

        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        CHECK_THROWS_AS(db.write({Point{"ok"}.addField("f", 1).setTimestamp(ignoreTimestamp),
                                  Point{"bad"}.addField("f", "bad\nvalue").setTimestamp(ignoreTimestamp)}),
                        InfluxDBException);
    }

    TEST_CASE("Batch rejects invalid points before adding any point", "[InfluxDBTest]")
    {
        using trompeloeil::_;

        auto mock = std::make_shared<TransportMock>();
        FORBID_CALL(*mock, send(_));

        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        db.batchOf(2);

        CHECK_THROWS_AS(db.write(Point{"p"}.addField("f", "bad\nvalue").setTimestamp(ignoreTimestamp)), InfluxDBException);
        CHECK(db.batchSize() == 0);

        CHECK_THROWS_AS(db.write({Point{"ok"}.addField("f", 1).setTimestamp(ignoreTimestamp),
                                  Point{"bad"}.addField("f", "bad\rvalue").setTimestamp(ignoreTimestamp)}),
                        InfluxDBException);
        CHECK(db.batchSize() == 0);

        db.flushBatch();
    }

    TEST_CASE("Batch accepts a valid point after a rejected point", "[InfluxDBTest]")
    {
        auto mock = std::make_shared<TransportMock>();
        InfluxDB db{std::make_unique<TransportAdapter>(mock)};
        db.batchOf(2);

        CHECK_THROWS_AS(db.write(Point{"bad"}.addField("f", "bad\nvalue").setTimestamp(ignoreTimestamp)), InfluxDBException);
        CHECK(db.batchSize() == 0);

        REQUIRE_CALL(*mock, send("ok f=1i 4567000000"));
        db.write(Point{"ok"}.addField("f", 1).setTimestamp(ignoreTimestamp));
        CHECK(db.batchSize() == 1);
        db.flushBatch();
    }

}
