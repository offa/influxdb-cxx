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
#include <cstdint>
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

        template <class T>
        concept CanAddField = requires(Point& point, T value) {
            point.addField("field", value);
        };

        static_assert(CanAddField<int>);
        static_assert(CanAddField<short>);
        static_assert(CanAddField<long>);
        static_assert(CanAddField<long long>);
        static_assert(CanAddField<std::int8_t>);
        static_assert(CanAddField<std::int16_t>);
        static_assert(CanAddField<std::int32_t>);
        static_assert(CanAddField<std::int64_t>);
        static_assert(CanAddField<signed char>);
        static_assert(CanAddField<unsigned int>);
        static_assert(CanAddField<unsigned short>);
        static_assert(CanAddField<unsigned long>);
        static_assert(CanAddField<unsigned long long>);
        static_assert(CanAddField<std::uint8_t>);
        static_assert(CanAddField<std::uint16_t>);
        static_assert(CanAddField<std::uint32_t>);
        static_assert(CanAddField<std::uint64_t>);
        static_assert(CanAddField<unsigned char>);
        static_assert(CanAddField<std::size_t>);
        static_assert(CanAddField<bool>);
        static_assert(CanAddField<double>);
        static_assert(CanAddField<float>);
        static_assert(CanAddField<std::string>);
        static_assert(CanAddField<const char*>);
        static_assert(CanAddField<Point::FieldValue>);
        static_assert(!CanAddField<char>);
        static_assert(!CanAddField<wchar_t>);
        static_assert(!CanAddField<char8_t>);
        static_assert(!CanAddField<char16_t>);
        static_assert(!CanAddField<char32_t>);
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
        checkExactField(fields, 0, "int_field", std::int64_t{3});
        checkExactField(fields, 1, "longlong_field", std::int64_t{1234});
        checkExactField(fields, 2, "string_field", std::string{"string value"});
        REQUIRE(fields[3].first == "double_field");
        REQUIRE(std::holds_alternative<double>(fields[3].second));
        CHECK_THAT(std::get<double>(fields[3].second), Catch::Matchers::WithinULP(double{3.859}, 0));
        checkExactField(fields, 4, "bool_true_field", true);
        checkExactField(fields, 5, "bool_false_field", false);
        checkExactField(fields, 6, "uint_field", std::int64_t{std::numeric_limits<unsigned int>::max()});
        checkExactField(fields, 7, "ulonglong_field", std::numeric_limits<std::uint64_t>::max());
    }

    TEST_CASE("Measurement of signed int type", "[PointTest]")
    {
        const auto point = Point{"test"}
                               .addField("int_f", static_cast<int>(-123))
                               .addField("int0_f", static_cast<int>(0))
                               .addField("longlongint_f", static_cast<long long int>(-1234567890LL));

        const auto& fields = point.getFields();
        REQUIRE(fields.size() == 3);
        checkExactField(fields, 0, "int_f", std::int64_t{-123});
        checkExactField(fields, 1, "int0_f", std::int64_t{0});
        checkExactField(fields, 2, "longlongint_f", std::int64_t{-1234567890});
    }

    TEST_CASE("Measurement of unsigned int type normalizes representable values to signed", "[PointTest]")
    {
        const auto point = Point{"test"}
                               .addField("uint_f", static_cast<unsigned int>(321))
                               .addField("ulonglongint_f", static_cast<unsigned long long int>(1234567890LL));

        const auto& fields = point.getFields();
        REQUIRE(fields.size() == 2);
        checkExactField(fields, 0, "uint_f", std::int64_t{321});
        checkExactField(fields, 1, "ulonglongint_f", std::int64_t{1234567890});
    }

    TEST_CASE("Measurement normalizes representable integer inputs to signed canonical alternative", "[PointTest]")
    {
        const auto point = Point{"test"}
                               .addField("int", 1)
                               .addField("long", static_cast<long>(2))
                               .addField("long_long", static_cast<long long>(3))
                               .addField("int8", std::int8_t{-4})
                               .addField("int16", std::int16_t{-5})
                               .addField("int32", std::int32_t{-6})
                               .addField("int64", std::int64_t{-7})
                               .addField("signed_char", static_cast<signed char>(-8))
                               .addField("unsigned_int", static_cast<unsigned int>(9))
                               .addField("unsigned_long", static_cast<unsigned long>(10))
                               .addField("unsigned_long_long", static_cast<unsigned long long>(11))
                               .addField("uint8", std::uint8_t{12})
                               .addField("uint16", std::uint16_t{13})
                               .addField("uint32", std::uint32_t{14})
                               .addField("uint64", std::uint64_t{15})
                               .addField("unsigned_char", static_cast<unsigned char>(16))
                               .addField("size", std::size_t{17});

        const auto& fields = point.getFields();
        REQUIRE(fields.size() == 17);
        checkExactField(fields, 0, "int", std::int64_t{1});
        checkExactField(fields, 1, "long", std::int64_t{2});
        checkExactField(fields, 2, "long_long", std::int64_t{3});
        checkExactField(fields, 3, "int8", std::int64_t{-4});
        checkExactField(fields, 4, "int16", std::int64_t{-5});
        checkExactField(fields, 5, "int32", std::int64_t{-6});
        checkExactField(fields, 6, "int64", std::int64_t{-7});
        checkExactField(fields, 7, "signed_char", std::int64_t{-8});
        checkExactField(fields, 8, "unsigned_int", std::int64_t{9});
        checkExactField(fields, 9, "unsigned_long", std::int64_t{10});
        checkExactField(fields, 10, "unsigned_long_long", std::int64_t{11});
        checkExactField(fields, 11, "uint8", std::int64_t{12});
        checkExactField(fields, 12, "uint16", std::int64_t{13});
        checkExactField(fields, 13, "uint32", std::int64_t{14});
        checkExactField(fields, 14, "uint64", std::int64_t{15});
        checkExactField(fields, 15, "unsigned_char", std::int64_t{16});
        checkExactField(fields, 16, "size", std::int64_t{17});
    }

    TEST_CASE("Measurement stores integer boundary values", "[PointTest]")
    {
        constexpr auto signedMaxAsUnsigned{static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())};
        constexpr auto aboveSignedMax{signedMaxAsUnsigned + std::uint64_t{1}};
        const auto point = Point{"test"}
                               .addField("int64_min", std::numeric_limits<std::int64_t>::min())
                               .addField("int64_max", std::numeric_limits<std::int64_t>::max())
                               .addField("uint64_signed_max", signedMaxAsUnsigned)
                               .addField("uint64_max", std::numeric_limits<std::uint64_t>::max())
                               .addField("above_signed_max", aboveSignedMax);

        const auto& fields = point.getFields();
        REQUIRE(fields.size() == 5);
        checkExactField(fields, 0, "int64_min", std::numeric_limits<std::int64_t>::min());
        checkExactField(fields, 1, "int64_max", std::numeric_limits<std::int64_t>::max());
        checkExactField(fields, 2, "uint64_signed_max", std::numeric_limits<std::int64_t>::max());
        checkExactField(fields, 3, "uint64_max", std::numeric_limits<std::uint64_t>::max());
        checkExactField(fields, 4, "above_signed_max", aboveSignedMax);
    }

    TEST_CASE("FieldValue supports explicit canonical integer construction", "[PointTest]")
    {
        const auto point = Point{"test"}
                               .addField("signed", Point::FieldValue{std::int64_t{-9}})
                               .addField("unsigned", Point::FieldValue{std::uint64_t{10}});

        const auto& fields = point.getFields();
        REQUIRE(fields.size() == 2);
        checkExactField(fields, 0, "signed", std::int64_t{-9});
        checkExactField(fields, 1, "unsigned", std::uint64_t{10});
    }

    TEST_CASE("Default FieldValue is a signed zero", "[PointTest]")
    {
        const Point::FieldValue value{};
        REQUIRE(std::holds_alternative<std::int64_t>(value));
        CHECK(std::get<std::int64_t>(value) == 0);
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
        CHECK_THROWS_AS(Point{"test"}.addField("", 1), InfluxDBException);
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
