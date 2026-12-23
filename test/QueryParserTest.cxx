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

#include "QueryParser.h"
#include "InfluxDB/InfluxDBException.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <string>
#include <string_view>
#include <variant>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

namespace influxdb::test
{
    namespace
    {
        template <class T>
        void checkField(const Point::FieldSet& fields, std::size_t index, std::string_view key, const T& expected)
        {
            REQUIRE(index < fields.size());
            CHECK(fields[index].first == key);
            REQUIRE(std::holds_alternative<T>(fields[index].second));
            CHECK(std::get<T>(fields[index].second) == expected);
        }
    }

    TEST_CASE("Query returns empty result when response has empty results array", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": []
}
)";

        CHECK(influxdb::internal::queryImpl(response).empty());
    }

    TEST_CASE("Query returns point for single result", "[QueryParserTest]")
    {
        const std::string response = R"(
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
)";

        const auto result = internal::queryImpl(response);
        REQUIRE(result.size() == 1);
        const auto& point = result[0];
        CHECK(point.getName() == "unittest");
        CHECK(std::format("{:%FT%T}Z", point.getTimestamp()) == "2021-01-01T00:11:22.123456789Z");
        CHECK(point.getTags() == Point::TagSet{{"host", "localhost"}});
        REQUIRE(point.getFields().size() == 1);
        checkField(point.getFields(), 0, "value", std::int64_t{112233});
    }

    TEST_CASE("Query returns multiple points for multiple results", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        {
          "name": "unittest",
          "tags": {"host": "host-0"},
          "columns": ["time", "value"],
          "values": [["2021-01-01T00:11:22.000000000Z", 100]]
        },
        {
          "name": "unittest",
          "tags": {"host": "host-1"},
          "columns": ["time", "value"],
          "values": [["2021-01-01T00:11:23.560000000Z", 30]]
        },
        {
          "name": "unittest",
          "tags": {"host": "host-2"},
          "columns": ["time", "value"],
          "values": [["2021-01-01T00:11:24.780000000Z", 54]]
        }
      ]
    }
  ]
}
)";

        const auto result = internal::queryImpl(response);
        REQUIRE(result.size() == 3);
        CHECK(result[0].getName() == "unittest");
        CHECK(result[0].getTags() == Point::TagSet{{"host", "host-0"}});
        checkField(result[0].getFields(), 0, "value", std::int64_t{100});
        CHECK(result[1].getName() == "unittest");
        CHECK(result[1].getTags() == Point::TagSet{{"host", "host-1"}});
        checkField(result[1].getFields(), 0, "value", std::int64_t{30});
        CHECK(result[2].getName() == "unittest");
        CHECK(result[2].getTags() == Point::TagSet{{"host", "host-2"}});
        checkField(result[2].getFields(), 0, "value", std::int64_t{54});
    }

    TEST_CASE("Query throws on invalid JSON response", "[QueryParserTest]")
    {
        const std::string response = R"(invalid-results ":x"]})";

        CHECK_THROWS_AS(internal::queryImpl(response), InfluxDBException);
    }

    TEST_CASE("Query handles empty measurement name", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        {
          "tags": {"host": "x"},
          "columns": ["time", "value"],
          "values": [["2021-01-01T00:11:22.000000000Z", 8]]
        }
      ]
    }
  ]
}
)";

        const auto result = internal::queryImpl(response);
        REQUIRE(result.size() == 1);
        CHECK(result[0].getName() == "");
        CHECK(result[0].getTags() == Point::TagSet{{"host", "x"}});
    }

    TEST_CASE("Query reads optional tags element", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        {
          "name": "x",
          "tags": {"type": "sp"},
          "columns": ["time", "value"],
          "values": [["2022-01-01T00:01:02.000000000Z", 99]]
        }
      ]
    }
  ]
}
)";

        const auto result = internal::queryImpl(response);
        REQUIRE(result.size() == 1);
        CHECK(result[0].getTags() == Point::TagSet{{"type", "sp"}});
    }

    TEST_CASE("Query skips empty tag and column names", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        {
          "name": "x",
          "tags": {"": "ignored", "empty": "", "null": null, "host": "a"},
          "columns": ["time", "", "value"],
          "values": [["2021-01-01T00:11:22.000000000Z", 1, 42]]
        }
      ]
    }
  ]
}
)";

        const auto result = internal::queryImpl(response);
        REQUIRE(result.size() == 1);
        const auto& point = result[0];
        REQUIRE(point.getTags().size() == 1);
        CHECK(point.getTags()[0].first == "host");
        CHECK(point.getTags()[0].second == "a");
        const auto& fields = point.getFields();
        REQUIRE(fields.size() == 1);
        checkField(fields, 0, "value", std::int64_t{42});
    }

    TEST_CASE("Query handles valid response with string values", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        {
          "name": "cpu",
          "columns": ["time", "value"],
          "values": [["2023-01-01T00:00:00Z", "high"]]
        }
      ]
    }
  ]
}
)";

        const auto result = influxdb::internal::queryImpl(response);
        REQUIRE(result.size() == 1);
        REQUIRE(result[0].getFields().size() == 1);
        checkField(result[0].getFields(), 0, "value", std::string{"high"});
    }

    TEST_CASE("Query handles valid response with boolean values", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        {
          "name": "status",
          "columns": ["time", "active"],
          "values": [["2023-01-01T00:00:00Z", true]]
        }
      ]
    }
  ]
}
)";

        const auto result = influxdb::internal::queryImpl(response);
        REQUIRE(result.size() == 1);
        REQUIRE(result[0].getFields().size() == 1);
        checkField(result[0].getFields(), 0, "active", true);
    }

    TEST_CASE("Query handles valid response with null values", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        {
          "name": "measurements",
          "columns": ["time", "value"],
          "values": [["2023-01-01T00:00:00Z", null]]
        }
      ]
    }
  ]
}
)";

        const auto result = influxdb::internal::queryImpl(response);
        REQUIRE(result.size() == 1);
        const auto& point = result[0];
        REQUIRE(point.getName() == "measurements");
        REQUIRE(point.getTags().empty());
        REQUIRE(point.getFields().empty());
    }

    TEST_CASE("Query handles response with missing series name", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        {
          "columns": ["time", "value"],
          "values": [["2023-01-01T00:00:00Z", 1221]]
        }
      ]
    }
  ]
}
)";

        const auto result = influxdb::internal::queryImpl(response);
        REQUIRE(result.size() == 1);
        const auto& point = result[0];
        REQUIRE(point.getName() == "");
        REQUIRE(point.getFields().size() == 1);
        REQUIRE(point.getTags().empty());
    }

    TEST_CASE("Query handles response with multiple series", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        {
          "name": "cpu",
          "columns": ["time", "value"],
          "values": [["2023-01-01T00:00:00Z", 80]]
        },
        {
          "name": "memory",
          "columns": ["time", "value"],
          "values": [["2023-01-01T00:00:00Z", 90]]
        }
      ]
    }
  ]
}
)";

        const auto result = influxdb::internal::queryImpl(response);
        REQUIRE(result.size() == 2);
        checkField(result[0].getFields(), 0, "value", std::int64_t{80});
        checkField(result[1].getFields(), 0, "value", std::int64_t{90});
    }

    TEST_CASE("Query handles response with empty columns array", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        {
          "name": "test",
          "columns": [],
          "values": []
        }
      ]
    }
  ]
}
)";

        const auto result = influxdb::internal::queryImpl(response);
        REQUIRE(result.size() == 0);
    }

    TEST_CASE("Query handles mismatched column and value counts", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        {
          "name": "test",
          "columns": ["time", "value1", "value2"],
          "values": [["2023-01-01T00:00:00Z", 123123]]
        }
      ]
    }
  ]
}
)";

        const auto result = influxdb::internal::queryImpl(response);
        REQUIRE(result.size() == 1);
        const auto& point = result[0];
        REQUIRE(point.getName() == "test");

        const auto& fields = point.getFields();
        REQUIRE(fields.size() == 1);

        const auto itr = std::ranges::find_if(fields,
                                              [](const auto& field)
                                              { return field.first == "value1"; });
        REQUIRE(itr != fields.end());
        REQUIRE(std::holds_alternative<std::int64_t>(itr->second));
        CHECK(std::get<std::int64_t>(itr->second) == std::int64_t{123123});

        REQUIRE(std::ranges::none_of(fields,
                                     [](const auto& field)
                                     { return field.first == "value2"; }));

        REQUIRE(point.getTags().empty());
    }

    TEST_CASE("Query handles non-string column names", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        {
          "name": "test",
          "columns": ["time", 123],
          "values": [["2023-01-01T00:00:00Z", 567999]]
        }
      ]
    }
  ]
}
)";

        const auto result = influxdb::internal::queryImpl(response);
        REQUIRE(result.size() == 1);
        const auto& point = result[0];
        REQUIRE(point.getName() == "test");
        REQUIRE(point.getFields().empty());
        REQUIRE(point.getTags().empty());
    }

    TEST_CASE("Query handles valid response with timestamp in different formats", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        {
          "name": "test",
          "columns": ["time", "value"],
          "values": [["2023-01-01T00:00:00Z", 9999]]
        }
      ]
    }
  ]
}
)";

        const auto result = influxdb::internal::queryImpl(response);
        REQUIRE(result.size() == 1);
    }

    TEST_CASE("Query throws on JSON parsing error", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        {
          "name": this is invalid JSON
          "columns": ["time", "value"]
        }
      ]
    }
  ]
}
)";

        CHECK_THROWS_AS(internal::queryImpl(response), InfluxDBException);
    }

    TEST_CASE("Query throws on InfluxDB error response", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "error": "database not found"
}
)";

        CHECK_THROWS_AS(influxdb::internal::queryImpl(response), InfluxDBException);
    }

    TEST_CASE("Query throws on InfluxDB 2 error response", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "code": "invalid",
  "message": "invalid query"
}
)";

        CHECK_THROWS_AS(influxdb::internal::queryImpl(response), InfluxDBException);
    }

    TEST_CASE("Query returns empty result for response with empty series array", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": []
    }
  ]
}
)";

        const auto result = influxdb::internal::queryImpl(response);
        REQUIRE(result.size() == 0);
    }

    TEST_CASE("Query throws on response with non-object series", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        "invalid_series"
      ]
    }
  ]
}
)";

        CHECK_THROWS_AS(influxdb::internal::queryImpl(response), InfluxDBException);
    }

    TEST_CASE("Query preserves negative integer values", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        {
          "name": "test",
          "columns": ["time", "value"],
          "values": [["2023-01-01T00:00:00Z", -9007199254740993]]
        }
      ]
    }
  ]
}
)";

        const auto result = internal::queryImpl(response);
        REQUIRE(result.size() == 1);
        REQUIRE(result[0].getFields().size() == 1);
        checkField(result[0].getFields(), 0, "value", std::int64_t{-9007199254740993});
    }

    TEST_CASE("Query preserves large integer precision", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        {
          "name": "test",
          "columns": ["time", "value"],
          "values": [["2023-01-01T00:00:00Z", 9007199254740993]]
        }
      ]
    }
  ]
}
)";

        const auto result = internal::queryImpl(response);
        REQUIRE(result.size() == 1);
        REQUIRE(result[0].getFields().size() == 1);
        checkField(result[0].getFields(), 0, "value", std::int64_t{9007199254740993});
    }

    TEST_CASE("Query preserves unsigned integer above signed range", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        {
          "name": "test",
          "columns": ["time", "value"],
          "values": [["2023-01-01T00:00:00Z", 18446744073709551615]]
        }
      ]
    }
  ]
}
)";

        const auto result = internal::queryImpl(response);
        REQUIRE(result.size() == 1);
        REQUIRE(result[0].getFields().size() == 1);
        checkField(result[0].getFields(), 0, "value", std::numeric_limits<std::uint64_t>::max());
    }

    TEST_CASE("Query normalizes integers at the signed boundary", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        {
          "name": "test",
          "columns": ["time", "signed_max", "above_signed_max"],
          "values": [["2023-01-01T00:00:00Z", 9223372036854775807, 9223372036854775808]]
        }
      ]
    }
  ]
}
)";

        const auto result = internal::queryImpl(response);
        REQUIRE(result.size() == 1);
        const auto& fields = result[0].getFields();
        REQUIRE(fields.size() == 2);
        checkField(fields, 0, "signed_max", std::numeric_limits<std::int64_t>::max());
        checkField(fields, 1, "above_signed_max", std::uint64_t{9223372036854775808ULL});
    }

    TEST_CASE("Query preserves floating point values", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        {
          "name": "test",
          "columns": ["time", "value"],
          "values": [["2023-01-01T00:00:00Z", 1.5]]
        }
      ]
    }
  ]
}
)";

        const auto result = internal::queryImpl(response);
        REQUIRE(result.size() == 1);
        const auto& fields = result[0].getFields();
        REQUIRE(fields.size() == 1);
        CHECK(fields[0].first == "value");
        REQUIRE(std::holds_alternative<double>(fields[0].second));
        CHECK_THAT(std::get<double>(fields[0].second), Catch::Matchers::WithinULP(1.5, 0));
    }

    TEST_CASE("Query does not coerce numeric strings to numbers", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        {
          "name": "test",
          "columns": ["time", "value"],
          "values": [["2023-01-01T00:00:00Z", "123"]]
        }
      ]
    }
  ]
}
)";

        const auto result = internal::queryImpl(response);
        REQUIRE(result.size() == 1);
        REQUIRE(result[0].getFields().size() == 1);
        checkField(result[0].getFields(), 0, "value", std::string{"123"});
    }

    TEST_CASE("Query returns ungrouped tag columns as string fields", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        {
          "name": "x",
          "columns": ["time", "type", "value"],
          "values": [["2023-01-01T00:00:00Z", "sp", 20]]
        }
      ]
    }
  ]
}
)";

        const auto result = internal::queryImpl(response);
        REQUIRE(result.size() == 1);
        CHECK(result[0].getTags().empty());
        const auto& fields = result[0].getFields();
        REQUIRE(fields.size() == 2);
        checkField(fields, 0, "type", std::string{"sp"});
        checkField(fields, 1, "value", std::int64_t{20});
    }

    TEST_CASE("Query throws on invalid timestamp", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        {
          "name": "test",
          "columns": ["time", "value"],
          "values": [["not-a-timestamp", 1]]
        }
      ]
    }
  ]
}
)";

        CHECK_THROWS_AS(internal::queryImpl(response), InfluxDBException);
    }

    TEST_CASE("Query throws on non-string timestamp", "[QueryParserTest]")
    {
        const std::string response = R"(
{
  "results": [
    {
      "statement_id": 0,
      "series": [
        {
          "name": "test",
          "columns": ["time", "value"],
          "values": [[1234567890, 1]]
        }
      ]
    }
  ]
}
)";

        CHECK_THROWS_AS(internal::queryImpl(response), InfluxDBException);
    }

    TEST_CASE("Response error check throws on error payloads", "[QueryParserTest]")
    {
        CHECK_THROWS_AS(internal::checkResponseError(R"({"error": "database not found"})"), InfluxDBException);
        CHECK_THROWS_AS(internal::checkResponseError(R"({"results": [{"statement_id": 0, "error": "error parsing query"}]})"), InfluxDBException);
        CHECK_THROWS_AS(internal::checkResponseError(R"({"results": [{"statement_id": 0}, {"statement_id": 1, "error": "failed"}]})"), InfluxDBException);
        CHECK_THROWS_AS(internal::checkResponseError(R"({"code": "invalid", "message": "invalid query"})"), InfluxDBException);
    }

    TEST_CASE("Response error check accepts non-error responses", "[QueryParserTest]")
    {
        CHECK_NOTHROW(internal::checkResponseError(""));
        CHECK_NOTHROW(internal::checkResponseError(" \n\t"));
        CHECK_NOTHROW(internal::checkResponseError("OK"));
        CHECK_NOTHROW(internal::checkResponseError(R"({"results": [{"statement_id": 0}]})"));
        CHECK_NOTHROW(internal::checkResponseError(R"({"results": [{"statement_id": 0, "error": null}]})"));
    }

}
