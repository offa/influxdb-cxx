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
#include <charconv>
#include <cmath>
#include <limits>
#include <system_error>
#include <variant>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>

namespace influxdb::test
{
    using namespace Catch::Matchers;

    TEST_CASE("Empty measurement", "[PointTest]")
    {
        const Point point{"test"};
        CHECK_THAT(point.getName(), Equals("test"));
        CHECK_THAT(point.getFields(), Equals(""));
        CHECK_THAT(point.getTags(), Equals(""));
    }

    TEST_CASE("Measurement with value", "[PointTest]")
    {
        const auto point = Point{"test"}.addField("field_name", "field_value");
        CHECK_THAT(point.getFields(), Equals(R"(field_name="field_value")"));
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

        CHECK_THAT(point.getFields(), Equals("int_field=3i,"
                                             "longlong_field=1234i,"
                                             "string_field=\"string value\","
                                             "double_field=3.859,"
                                             "bool_true_field=true,"
                                             "bool_false_field=false,"
                                             "uint_field=4294967295u,"
                                             "ulonglong_field=18446744073709551615u"));
    }

    TEST_CASE("Measurement of signed int type", "[PointTest]")
    {
        const auto point = Point{"test"}
                               .addField("int_f", static_cast<int>(-123))
                               .addField("int0_f", static_cast<int>(0))
                               .addField("longlongint_f", static_cast<long long int>(-1234567890LL));
        CHECK_THAT(point.getFields(), Equals(R"(int_f=-123i,int0_f=0i,longlongint_f=-1234567890i)"));
    }

    TEST_CASE("Measurement of unsigned int type", "[PointTest]")
    {
        const auto point = Point{"test"}
                               .addField("uint_f", static_cast<unsigned int>(321))
                               .addField("ulonglongint_f", static_cast<unsigned long long int>(1234567890LL));
        CHECK_THAT(point.getFields(), Equals(R"(uint_f=321u,ulonglongint_f=1234567890u)"));
    }

    TEST_CASE("Measurement of double type", "[PointTest]")
    {
        const auto point = Point{"test"}
                               .addField("double_f", double{-456.78934345});
        CHECK_THAT(point.getFields(), Equals(R"(double_f=-456.78934345)"));
    }

    TEST_CASE("Measurement of float type", "[PointTest]")
    {
        const auto point = Point{"test"}.addField("float_f", 3.141592f);
        REQUIRE(std::holds_alternative<float>(point.getFieldSet().front().second));
        CHECK_THAT(point.getFields(), Equals(R"(float_f=3.141592)"));
    }

    TEST_CASE("Measurement of bool type", "[PointTest]")
    {
        const auto point = Point{"test"}
                               .addField("bool_f", true);
        CHECK_THAT(point.getFields(), Equals(R"(bool_f=true)"));
    }

    TEST_CASE("Measurement of string type", "[PointTest]")
    {
        const auto point = Point{"test"}
                               .addField("stdstring_f", std::string{"aAa bBB Ccc"})
                               .addField("cstr_f", "dD Ee");
        CHECK_THAT(point.getFields(), Equals(R"(stdstring_f="aAa bBB Ccc",cstr_f="dD Ee")"));
    }

    TEST_CASE("Field with empty name is not added", "[PointTest]")
    {
        const auto point = Point{"test"}.addField("", "not added");
        CHECK_THAT(point.getFields(), Equals(""));
    }

    TEST_CASE("Field with empty value is added", "[PointTest]")
    {
        const auto point = Point{"test"}.addField("added", "");
        CHECK_THAT(point.getFields(), Equals("added=\"\""));
    }

    TEST_CASE("Measurement with tag", "[PointTest]")
    {
        const auto point = Point{"test"}.addTag("tag_name", "tag_value");
        CHECK_THAT(point.getTags(), Equals("tag_name=tag_value"));
    }

    TEST_CASE("Measurement with multiple tags", "[PointTest]")
    {
        const auto point = Point{"test"}
                               .addTag("tag_0", "value_0")
                               .addTag("tag_1", "value_1")
                               .addTag("tag_2", "value_2");
        CHECK_THAT(point.getTags(), Equals("tag_0=value_0,tag_1=value_1,tag_2=value_2"));
    }

    TEST_CASE("Empty tag value is not added", "[PointTest]")
    {
        const auto point = Point{"test"}.addTag("tag", "");
        CHECK_THAT(point.getTags(), Equals(""));
    }

    TEST_CASE("Empty tag key is not added", "[PointTest]")
    {
        const auto point = Point{"test"}.addTag("", "value");
        CHECK_THAT(point.getTags(), Equals(""));
    }

    TEST_CASE("Measurement with specific time stamp", "[PointTest]")
    {
        const std::chrono::time_point<std::chrono::system_clock> timeStamp{std::chrono::milliseconds{1572830915}};
        const auto point = Point{"test"}.setTimestamp(timeStamp);
        CHECK(point.getTimestamp() == timeStamp);
    }

    TEST_CASE("Double field values round-trip through getFields", "[PointTest]")
    {
        const auto checkValue = [](double value)
        {
            const auto point = Point{"test"}.addField("float_field", value);
            const auto fields = point.getFields();
            const auto separator = fields.find('=');
            REQUIRE(separator != std::string::npos);
            const auto number = fields.substr(separator + 1);

            double parsed{};
            const auto [ptr, ec] = std::from_chars(number.data(), number.data() + number.size(), parsed);
            CAPTURE(value, number);
            REQUIRE(ec == std::errc{});
            REQUIRE(ptr == number.data() + number.size());
            if (std::signbit(value))
            {
                REQUIRE(std::signbit(parsed));
            }
            REQUIRE_THAT(parsed, WithinULP(value, 0));
        };

        checkValue(1e-300);
        checkValue(3.859);
    }

    TEST_CASE("Float field values round-trip through getFields", "[PointTest]")
    {
        const auto checkValue = [](float value)
        {
            const auto point = Point{"test"}.addField("float_field", value);
            REQUIRE(std::holds_alternative<float>(point.getFieldSet().front().second));
            const auto fields = point.getFields();
            const auto separator = fields.find('=');
            REQUIRE(separator != std::string::npos);
            const auto number = fields.substr(separator + 1);

            float parsed{};
            const auto [ptr, ec] = std::from_chars(number.data(), number.data() + number.size(), parsed);
            CAPTURE(value, number);
            REQUIRE(ec == std::errc{});
            REQUIRE(ptr == number.data() + number.size());
            if (std::signbit(value))
            {
                REQUIRE(std::signbit(parsed));
            }
            REQUIRE_THAT(parsed, WithinULP(value, 0));
        };

        checkValue(1.2345e-34f);
        checkValue(3.141592f);
        checkValue(555.5555f);
        checkValue(1.0f);
    }
}
