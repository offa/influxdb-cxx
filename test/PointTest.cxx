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

#include "InfluxDB/Point.h"
#include "InfluxDB/InfluxDBException.h"
#include <chrono>
#include <cmath>
#include <cstddef>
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
        void checkExactField(const Point::FieldSet& fields, std::size_t index, std::string_view key, const T& expected)
        {
            REQUIRE(index < fields.size());
            CHECK(fields[index].first == key);
            REQUIRE(std::holds_alternative<T>(fields[index].second));
            CHECK(std::get<T>(fields[index].second) == expected);
        }
    }

    TEST_CASE("Point with measurement and no fields or tags", "[PointTest]")
    {
        const Point point{"test"};
        CHECK(point.getName() == "test");
        CHECK(point.getFields().empty());
        CHECK(point.getTags().empty());
    }

    TEST_CASE("Point can represent a query result without a measurement name", "[PointTest]")
    {
        const Point point{""};
        CHECK(point.getName() == "");
    }

    TEST_CASE("Measurement with value", "[PointTest]")
    {
        const auto point = Point{"test"}.addField("field_name", "field_value");
        checkExactField(point.getFields(), 0, "field_name", std::string{"field_value"});
    }

    TEST_CASE("Measurement with values of different types", "[PointTest]")
    {
        const auto point = Point{"test"}
                               .addField("int_field", 3)
                               .addField("longlong_field", 1234LL)
                               .addField("string_field", "string value")
                               .addField("double_field", double{3.859})
                               .addField("bool_true_field", true)
                               .addField("bool_false_field", false)
                               .addField("uint_field", std::numeric_limits<unsigned int>::max())
                               .addField("ulonglong_field", std::numeric_limits<unsigned long long int>::max());

        const auto& fields = point.getFields();
        REQUIRE(fields.size() == 8);
        checkExactField(fields, 0, "int_field", 3);
        checkExactField(fields, 1, "longlong_field", 1234LL);
        checkExactField(fields, 2, "string_field", std::string{"string value"});
        REQUIRE(fields[3].first == "double_field");
        REQUIRE(std::holds_alternative<double>(fields[3].second));
        CHECK_THAT(std::get<double>(fields[3].second), Catch::Matchers::WithinULP(double{3.859}, 0));
        checkExactField(fields, 4, "bool_true_field", true);
        checkExactField(fields, 5, "bool_false_field", false);
        checkExactField(fields, 6, "uint_field", std::numeric_limits<unsigned int>::max());
        checkExactField(fields, 7, "ulonglong_field", std::numeric_limits<unsigned long long int>::max());
    }

    TEST_CASE("Measurement of signed int type", "[PointTest]")
    {
        const auto point = Point{"test"}
                               .addField("int_f", static_cast<int>(-123))
                               .addField("int0_f", static_cast<int>(0))
                               .addField("longlongint_f", static_cast<long long int>(-1234567890LL));

        const auto& fields = point.getFields();
        REQUIRE(fields.size() == 3);
        checkExactField(fields, 0, "int_f", -123);
        checkExactField(fields, 1, "int0_f", 0);
        checkExactField(fields, 2, "longlongint_f", -1234567890LL);
    }

    TEST_CASE("Measurement of unsigned int type", "[PointTest]")
    {
        const auto point = Point{"test"}
                               .addField("uint_f", static_cast<unsigned int>(321))
                               .addField("ulonglongint_f", static_cast<unsigned long long int>(1234567890LL));

        const auto& fields = point.getFields();
        REQUIRE(fields.size() == 2);
        checkExactField(fields, 0, "uint_f", static_cast<unsigned int>(321));
        checkExactField(fields, 1, "ulonglongint_f", static_cast<unsigned long long int>(1234567890LL));
    }

    TEST_CASE("Measurement of double type", "[PointTest]")
    {
        const auto point = Point{"test"}
                               .addField("double_f", double{-456.78934345});
        const auto& fields = point.getFields();
        REQUIRE(fields.size() == 1);
        CHECK(fields[0].first == "double_f");
        REQUIRE(std::holds_alternative<double>(fields[0].second));
        CHECK_THAT(std::get<double>(fields[0].second), Catch::Matchers::WithinULP(double{-456.78934345}, 0));
    }

    TEST_CASE("Measurement of float type", "[PointTest]")
    {
        const auto point = Point{"test"}.addField("float_f", 3.141592f);
        const auto& fields = point.getFields();
        REQUIRE(fields.size() == 1);
        CHECK(fields[0].first == "float_f");
        REQUIRE(std::holds_alternative<float>(fields[0].second));
        CHECK_THAT(std::get<float>(fields[0].second), Catch::Matchers::WithinULP(3.141592f, 0));
    }

    TEST_CASE("Measurement of bool type", "[PointTest]")
    {
        const auto point = Point{"test"}
                               .addField("bool_f", true);
        checkExactField(point.getFields(), 0, "bool_f", true);
    }

    TEST_CASE("Measurement of string type", "[PointTest]")
    {
        const auto point = Point{"test"}
                               .addField("stdstring_f", std::string{"aAa bBB Ccc"})
                               .addField("cstr_f", "dD Ee");

        const auto& fields = point.getFields();
        REQUIRE(fields.size() == 2);
        checkExactField(fields, 0, "stdstring_f", std::string{"aAa bBB Ccc"});
        checkExactField(fields, 1, "cstr_f", std::string{"dD Ee"});
    }

    TEST_CASE("Field with empty name is rejected", "[PointTest]")
    {
        CHECK_THROWS_AS(Point{"test"}.addField("", "not added"), InfluxDBException);
    }

    TEST_CASE("Field with empty value is added", "[PointTest]")
    {
        const auto point = Point{"test"}.addField("added", "");
        checkExactField(point.getFields(), 0, "added", std::string{});
    }

    TEST_CASE("Measurement with tag", "[PointTest]")
    {
        const auto point = Point{"test"}.addTag("tag_name", "tag_value");
        CHECK(point.getTags() == Point::TagSet{{"tag_name", "tag_value"}});
    }

    TEST_CASE("Measurement with multiple tags", "[PointTest]")
    {
        const auto point = Point{"test"}
                               .addTag("tag_0", "value_0")
                               .addTag("tag_1", "value_1")
                               .addTag("tag_2", "value_2");
        CHECK(point.getTags() == Point::TagSet{{"tag_0", "value_0"},
                                               {"tag_1", "value_1"},
                                               {"tag_2", "value_2"}});
    }

    TEST_CASE("Empty tag value is not added", "[PointTest]")
    {
        const auto point = Point{"test"}.addTag("tag", "");
        CHECK(point.getTags().empty());
    }

    TEST_CASE("Empty tag key with value is rejected", "[PointTest]")
    {
        CHECK_THROWS_AS(Point{"test"}.addTag("", "value"), InfluxDBException);
    }

    TEST_CASE("Empty tag key and value is omitted", "[PointTest]")
    {
        const auto point = Point{"test"}.addTag("", "");
        CHECK(point.getTags().empty());
    }

    TEST_CASE("Field stores non-finite floating-point values", "[PointTest]")
    {
        const auto checkDouble = [](double value)
        {
            const auto point = Point{"test"}.addField("double_f", value);
            const auto& fields = point.getFields();
            REQUIRE(fields.size() == 1);
            CHECK(fields.front().first == "double_f");
            REQUIRE(std::holds_alternative<double>(fields.front().second));
            const auto actual = std::get<double>(fields.front().second);
            if (std::isnan(value))
            {
                CHECK(std::isnan(actual));
            }
            else
            {
                CHECK(std::isinf(actual));
                CHECK(std::signbit(actual) == std::signbit(value));
            }
        };

        const auto checkFloat = [](float value)
        {
            const auto point = Point{"test"}.addField("float_f", value);
            const auto& fields = point.getFields();
            REQUIRE(fields.size() == 1);
            CHECK(fields.front().first == "float_f");
            REQUIRE(std::holds_alternative<float>(fields.front().second));
            const auto actual = std::get<float>(fields.front().second);
            if (std::isnan(value))
            {
                CHECK(std::isnan(actual));
            }
            else
            {
                CHECK(std::isinf(actual));
                CHECK(std::signbit(actual) == std::signbit(value));
            }
        };

        checkDouble(std::numeric_limits<double>::quiet_NaN());
        checkDouble(std::numeric_limits<double>::infinity());
        checkDouble(-std::numeric_limits<double>::infinity());
        checkFloat(std::numeric_limits<float>::quiet_NaN());
        checkFloat(std::numeric_limits<float>::infinity());
        checkFloat(-std::numeric_limits<float>::infinity());
    }

    TEST_CASE("Measurement with specific time stamp", "[PointTest]")
    {
        const std::chrono::time_point<std::chrono::system_clock> timeStamp{std::chrono::milliseconds{1572830915}};
        const auto point = Point{"test"}.setTimestamp(timeStamp);
        CHECK(point.getTimestamp() == timeStamp);
    }
}
