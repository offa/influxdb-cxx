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

#include "LineProtocol.h"
#include "InfluxDB/InfluxDBException.h"
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <locale>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

namespace influxdb::test
{
    using namespace Catch::Matchers;

    namespace
    {
        constexpr std::chrono::time_point<std::chrono::system_clock> ignoreTimestamp(std::chrono::milliseconds(54));

        LineProtocol withDefaults()
        {
            return LineProtocol{{}, TimePrecision::NanoSeconds};
        }

        std::string escapeStringElement(LineProtocol::ElementType type, std::string_view element)
        {
            std::string output;
            output.reserve(element.size());
            LineProtocol::appendStringElement(output, type, element);
            return output;
        }

        template <class T>
        std::string formatAndParse(const LineProtocol& lineProtocol, T value)
        {
            const auto line = lineProtocol.format(Point{"p"}.addField("value", value).setTimestamp(ignoreTimestamp));
            const std::string prefix{"p value="};
            const std::string suffix{" 54000000"};

            REQUIRE_THAT(line, StartsWith(prefix));
            REQUIRE_THAT(line, EndsWith(suffix));

            const auto number = line.substr(prefix.size(), line.size() - prefix.size() - suffix.size());
            T parsed{};
            const auto [ptr, ec] = std::from_chars(number.data(), number.data() + number.size(), parsed);
            CAPTURE(value, number);
            REQUIRE(ec == std::errc{});
            REQUIRE(ptr == number.data() + number.size());
            if (std::signbit(value))
            {
                REQUIRE(std::signbit(parsed));
            }
            REQUIRE_THAT(parsed, WithinULP(value, 0));
            return number;
        }

        class MutablePoint final : public Point
        {
        public:
            explicit MutablePoint(const std::string& measurement)
                : Point{measurement}
            {
            }

            void setMeasurement(std::string measurement)
            {
                mMeasurement = std::move(measurement);
            }

            void addRawTag(std::string key, std::string value)
            {
                mTags.emplace_back(std::move(key), std::move(value));
            }

            void addRawField(std::string key, Point::FieldValue value)
            {
                mFields.emplace_back(std::move(key), std::move(value));
            }
        };

        class GroupingPunct : public std::numpunct<char>
        {
        protected:
            char do_decimal_point() const override
            {
                return ',';
            }

            char do_thousands_sep() const override
            {
                return '.';
            }

            std::string do_grouping() const override
            {
                return "\3";
            }
        };

        class LocaleGuard
        {
        public:
            explicit LocaleGuard(const std::locale& locale)
                : previous{std::locale::global(locale)}
            {
            }

            ~LocaleGuard() noexcept
            {
                std::locale::global(previous);
            }

            LocaleGuard(const LocaleGuard&) = delete;
            LocaleGuard& operator=(const LocaleGuard&) = delete;

        private:
            std::locale previous;
        };
    }


    TEST_CASE("Format rejects a point with no fields", "[LineProtocolTest]")
    {
        const auto point = Point{"p0"}.setTimestamp(ignoreTimestamp);
        const auto lineProtocol = withDefaults();
        CHECK_THROWS_AS(lineProtocol.format(point), InfluxDBException);
    }

    TEST_CASE("Validation rejects invalid points", "[LineProtocolTest]")
    {
        SECTION("Valid point")
        {
            const auto point = Point{"p"}.addField("f", 1).setTimestamp(ignoreTimestamp);
            CHECK_NOTHROW(LineProtocol::validate(point));
        }

        SECTION("Empty measurement")
        {
            MutablePoint point{"valid"};
            point.addRawField("f", Point::FieldValue{std::int64_t{1}});
            point.setMeasurement("");
            CHECK_THROWS_AS(LineProtocol::validate(point), InfluxDBException);
        }

        SECTION("Comment measurement")
        {
            MutablePoint point{"valid"};
            point.addRawField("f", Point::FieldValue{std::int64_t{1}});
            point.setMeasurement("#comment");
            CHECK_THROWS_AS(LineProtocol::validate(point), InfluxDBException);
        }

        SECTION("Fieldless point")
        {
            MutablePoint point{"valid"};
            CHECK_THROWS_AS(LineProtocol::validate(point), InfluxDBException);
        }

        SECTION("Empty field key")
        {
            MutablePoint point{"valid"};
            point.addRawField("", Point::FieldValue{std::int64_t{1}});
            CHECK_THROWS_AS(LineProtocol::validate(point), InfluxDBException);
        }

        SECTION("Empty tag key with non-empty value")
        {
            MutablePoint point{"valid"};
            point.addRawField("f", Point::FieldValue{std::int64_t{1}});
            point.addRawTag("", "value");
            CHECK_THROWS_AS(LineProtocol::validate(point), InfluxDBException);
        }

        SECTION("Newline in tag value")
        {
            MutablePoint point{"valid"};
            point.addRawField("f", Point::FieldValue{std::int64_t{1}});
            point.addRawTag("key", "bad\nvalue");
            CHECK_THROWS_AS(LineProtocol::validate(point), InfluxDBException);
        }

        SECTION("Ordinary backslash in field key")
        {
            MutablePoint point{"valid"};
            point.addRawField(R"(field_k\ey)", Point::FieldValue{std::int64_t{1}});
            CHECK_NOTHROW(LineProtocol::validate(point));
        }

        SECTION("Ambiguous backslash in field key")
        {
            MutablePoint point{"valid"};
            point.addRawField(R"(bad\ key)", Point::FieldValue{std::int64_t{1}});
            CHECK_THROWS_AS(LineProtocol::validate(point), InfluxDBException);
        }

        SECTION("Newline in field value")
        {
            const auto point = Point{"p"}
                                   .addField("f", "bad\nvalue")
                                   .setTimestamp(ignoreTimestamp);
            CHECK_THROWS_AS(LineProtocol::validate(point), InfluxDBException);
        }

        SECTION("Non-finite field value")
        {
            const auto point = Point{"p"}
                                   .addField("f", std::numeric_limits<double>::quiet_NaN())
                                   .setTimestamp(ignoreTimestamp);
            CHECK_THROWS_AS(LineProtocol::validate(point), InfluxDBException);
        }
    }

    TEST_CASE("format formats a range of points", "[LineProtocolTest]")
    {
        const auto point = Point{"p"}
                               .addField("f", R"(a "b" \c)")
                               .addTag("t", "v")
                               .setTimestamp(ignoreTimestamp);
        const LineProtocol single{"global=true", TimePrecision::NanoSeconds};

        const std::vector<Point> points{point, point};
        CHECK_THAT(single.format(points), Equals("p,global=true,t=v f=\"a \\\"b\\\" \\\\c\" 54000000\n"
                                                 "p,global=true,t=v f=\"a \\\"b\\\" \\\\c\" 54000000"));
    }

    TEST_CASE("format returns an empty string for an empty range", "[LineProtocolTest]")
    {
        const std::vector<Point> points;
        CHECK(withDefaults().format(points).empty());
    }

    TEST_CASE("Measurement with value", "[LineProtocolTest]")
    {
        const auto point = Point{"p0"}.addField("f0", "1").setTimestamp(ignoreTimestamp);
        const auto lineProtocol = withDefaults();
        CHECK_THAT(lineProtocol.format(point), Equals(R"(p0 f0="1" 54000000)"));
    }

    TEST_CASE("Measurement with different types", "[LineProtocolTest]")
    {
        const auto point = Point{"multitype"}
                               .addField("int_value", 567)
                               .addField("longlong_value", 1234567890LL)
                               .addField("double_value", 123.4567)
                               .addField("string_value", "abc def ghi")
                               .addField("bool_true_field", true)
                               .addField("bool_false_field", false)
                               .addField("uint_field", std::numeric_limits<unsigned int>::max())
                               .addField("ulonglong_field", std::numeric_limits<unsigned long long int>::max())
                               .setTimestamp(ignoreTimestamp);

        const auto lineProtocol = withDefaults();
        CHECK_THAT(lineProtocol.format(point), Equals("multitype "
                                                      "int_value=567i,"
                                                      "longlong_value=1234567890i,"
                                                      "double_value=123.4567,"
                                                      "string_value=\"abc def ghi\","
                                                      "bool_true_field=true,"
                                                      "bool_false_field=false,"
                                                      "uint_field=4294967295i,"
                                                      "ulonglong_field=18446744073709551615u"
                                                      " 54000000"));
    }

    TEST_CASE("Integer field values normalize to signed representation and preserve unsigned boundaries", "[LineProtocolTest]")
    {
        constexpr auto signedMaxAsUnsigned{static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())};
        constexpr auto aboveSignedMax{signedMaxAsUnsigned + std::uint64_t{1}};
        const auto point = Point{"p"}
                               .addField("int64_min", std::numeric_limits<std::int64_t>::min())
                               .addField("int64_max", std::numeric_limits<std::int64_t>::max())
                               .addField("uint64_small", std::uint64_t{5})
                               .addField("uint64_signed_max", signedMaxAsUnsigned)
                               .addField("uint64_max", std::numeric_limits<std::uint64_t>::max())
                               .addField("above_signed_max", aboveSignedMax)
                               .addField("signed_small", std::int64_t{-5})
                               .setTimestamp(ignoreTimestamp);

        CHECK_THAT(withDefaults().format(point),
                   Equals("p int64_min=-9223372036854775808i,"
                          "int64_max=9223372036854775807i,"
                          "uint64_small=5i,"
                          "uint64_signed_max=9223372036854775807i,"
                          "uint64_max=18446744073709551615u,"
                          "above_signed_max=9223372036854775808u,"
                          "signed_small=-5i"
                          " 54000000"));
    }

    TEST_CASE("Explicit unsigned FieldValue writes the unsigned suffix", "[LineProtocolTest]")
    {
        const auto point = Point{"p"}
                               .addField("f", Point::FieldValue{std::uint64_t{5}})
                               .setTimestamp(ignoreTimestamp);
        CHECK_THAT(withDefaults().format(point), Equals("p f=5u 54000000"));
    }

    TEST_CASE("Double field values round-trip", "[LineProtocolTest]")
    {
        const auto lineProtocol = withDefaults();

        CHECK(formatAndParse(lineProtocol, 1e-300) != "0");
        formatAndParse(lineProtocol, std::numeric_limits<double>::min());
        formatAndParse(lineProtocol, std::numeric_limits<double>::denorm_min());
        formatAndParse(lineProtocol, std::numeric_limits<double>::max());
        CHECK(formatAndParse(lineProtocol, 0.1) == "0.1");
        CHECK(formatAndParse(lineProtocol, 3.859) == "3.859");
        CHECK(formatAndParse(lineProtocol, -0.0) == "-0");
        formatAndParse(lineProtocol, 123456789.0);
        // A line-protocol float has no 'i' suffix, so "1" remains a float.
        CHECK(formatAndParse(lineProtocol, 1.0) == "1");
    }

    TEST_CASE("Float field values round-trip", "[LineProtocolTest]")
    {
        const auto lineProtocol = withDefaults();

        CHECK(formatAndParse(lineProtocol, 3.141592f) == "3.141592");
        formatAndParse(lineProtocol, 1.2345e-34f);
        formatAndParse(lineProtocol, 555.5555f);
        formatAndParse(lineProtocol, std::numeric_limits<float>::min());
        formatAndParse(lineProtocol, std::numeric_limits<float>::denorm_min());
        formatAndParse(lineProtocol, std::numeric_limits<float>::max());
        CHECK(formatAndParse(lineProtocol, 1.0f) == "1");
        CHECK(formatAndParse(lineProtocol, -0.0f) == "-0");
    }

    TEST_CASE("Measurement with multiple values", "[LineProtocolTest]")
    {
        const auto point = Point{"multiFieldPoint"}
                               .addField("value0", 4455)
                               .addField("value1", 99807)
                               .addField("value2", 2334)
                               .setTimestamp(ignoreTimestamp);
        const auto lineProtocol = withDefaults();
        CHECK_THAT(lineProtocol.format(point), Equals("multiFieldPoint value0=4455i,"
                                                      "value1=99807i,"
                                                      "value2=2334i"
                                                      " 54000000"));
    }

    TEST_CASE("Measurement with tag", "[LineProtocolTest]")
    {
        const auto point = Point{"taggedPoint"}
                               .addField("x", 5)
                               .addTag("tag0", "value0")
                               .setTimestamp(ignoreTimestamp);
        const auto lineProtocol = withDefaults();
        CHECK_THAT(lineProtocol.format(point), Equals(R"(taggedPoint,tag0=value0 x=5i 54000000)"));
    }

    TEST_CASE("Measurement with multiple tags", "[LineProtocolTest]")
    {
        const auto point = Point{"taggedPoint"}
                               .addField("y", 9)
                               .addTag("t0", "v0")
                               .addTag("t1", "v1")
                               .addTag("t2", "v2")
                               .setTimestamp(ignoreTimestamp);
        const auto lineProtocol = withDefaults();
        CHECK_THAT(lineProtocol.format(point), Equals(R"(taggedPoint,t0=v0,t1=v1,t2=v2 y=9i 54000000)"));
    }

    TEST_CASE("Timestamp with write precisions", "[LineProtocolTest]")
    {
        constexpr std::chrono::time_point<std::chrono::system_clock> t{std::chrono::seconds{15}};

        const LineProtocol s{{}, TimePrecision::Seconds};
        CHECK_THAT(s.format(Point{"p"}.addField("f", 1).setTimestamp(t)), Equals(R"(p f=1i 15)"));

        const LineProtocol milli{{}, TimePrecision::MilliSeconds};
        CHECK_THAT(milli.format(Point{"p"}.addField("f", 1).setTimestamp(t)), Equals(R"(p f=1i 15000)"));

        const LineProtocol micro{{}, TimePrecision::MicroSeconds};
        CHECK_THAT(micro.format(Point{"p"}.addField("f", 1).setTimestamp(t)), Equals(R"(p f=1i 15000000)"));

        const LineProtocol nano{{}, TimePrecision::NanoSeconds};
        CHECK_THAT(nano.format(Point{"p"}.addField("f", 1).setTimestamp(t)), Equals(R"(p f=1i 15000000000)"));
    }

    TEST_CASE("Adds global tag", "[LineProtocolTest]")
    {
        const auto point = Point{"p0"}
                               .addField("n", 0)
                               .setTimestamp(ignoreTimestamp);
        const LineProtocol lineProtocol{"global=true", TimePrecision::NanoSeconds};
        CHECK_THAT(lineProtocol.format(point), Equals(R"(p0,global=true n=0i 54000000)"));
    }

    TEST_CASE("Adds global tag to existing tags", "[LineProtocolTest]")
    {
        const auto point = Point{"p0"}
                               .addField("n", 0)
                               .addTag("local", "1")
                               .setTimestamp(ignoreTimestamp);
        const LineProtocol lineProtocol{"global=true", TimePrecision::NanoSeconds};
        CHECK_THAT(lineProtocol.format(point), Equals(R"(p0,global=true,local=1 n=0i 54000000)"));
    }

    TEST_CASE("Adds multiple global tags", "[LineProtocolTest]")
    {
        const auto point = Point{"p1"}
                               .addField("n", 1)
                               .addTag("pointtag", "3")
                               .setTimestamp(ignoreTimestamp);
        const LineProtocol lineProtocol{"a=0,b=1,c=2", TimePrecision::NanoSeconds};
        CHECK_THAT(lineProtocol.format(point), Equals(R"(p1,a=0,b=1,c=2,pointtag=3 n=1i 54000000)"));
    }

    TEST_CASE("Appends an escaped string element to existing output", "[LineProtocolTest]")
    {
        std::string output{"prefix,"};
        LineProtocol::appendStringElement(output, LineProtocol::ElementType::TagValue, "a b");
        CHECK_THAT(output, Equals(R"(prefix,a\ b)"));
    }

    TEST_CASE("Escapes Measurement string element", "[LineProtocolTest]")
    {
        CHECK_THAT(escapeStringElement(LineProtocol::ElementType::Measurement, "no_escape"), Equals("no_escape"));
        CHECK_THAT(escapeStringElement(LineProtocol::ElementType::Measurement, "escape space"), Equals(R"(escape\ space)"));
        CHECK_THAT(escapeStringElement(LineProtocol::ElementType::Measurement, "escape,comma"), Equals(R"(escape\,comma)"));
        CHECK_THAT(escapeStringElement(LineProtocol::ElementType::Measurement, "escape, multiple"), Equals(R"(escape\,\ multiple)"));
    }

    TEST_CASE("Escapes Tag key string element", "[LineProtocolTest]")
    {
        CHECK_THAT(escapeStringElement(LineProtocol::ElementType::TagKey, "no_escape"), Equals("no_escape"));
        CHECK_THAT(escapeStringElement(LineProtocol::ElementType::TagKey, "escape,comma"), Equals(R"(escape\,comma)"));
        CHECK_THAT(escapeStringElement(LineProtocol::ElementType::TagKey, "escape space"), Equals(R"(escape\ space)"));
        CHECK_THAT(escapeStringElement(LineProtocol::ElementType::TagKey, "escape=equal"), Equals(R"(escape\=equal)"));
        CHECK_THAT(escapeStringElement(LineProtocol::ElementType::TagKey, "escape = multiple,"), Equals(R"(escape\ \=\ multiple\,)"));
    }

    TEST_CASE("Escapes Tag value string element", "[LineProtocolTest]")
    {
        CHECK_THAT(escapeStringElement(LineProtocol::ElementType::TagValue, "no_escape"), Equals("no_escape"));
        CHECK_THAT(escapeStringElement(LineProtocol::ElementType::TagValue, "escape,comma"), Equals(R"(escape\,comma)"));
        CHECK_THAT(escapeStringElement(LineProtocol::ElementType::TagValue, "escape space"), Equals(R"(escape\ space)"));
        CHECK_THAT(escapeStringElement(LineProtocol::ElementType::TagValue, "escape=equal"), Equals(R"(escape\=equal)"));
        CHECK_THAT(escapeStringElement(LineProtocol::ElementType::TagValue, "escape = multiple,"), Equals(R"(escape\ \=\ multiple\,)"));
    }

    TEST_CASE("Escapes Field key string element", "[LineProtocolTest]")
    {
        CHECK_THAT(escapeStringElement(LineProtocol::ElementType::FieldKey, "no_escape"), Equals("no_escape"));
        CHECK_THAT(escapeStringElement(LineProtocol::ElementType::FieldKey, "escape,comma"), Equals(R"(escape\,comma)"));
        CHECK_THAT(escapeStringElement(LineProtocol::ElementType::FieldKey, "escape space"), Equals(R"(escape\ space)"));
        CHECK_THAT(escapeStringElement(LineProtocol::ElementType::FieldKey, "escape=equal"), Equals(R"(escape\=equal)"));
        CHECK_THAT(escapeStringElement(LineProtocol::ElementType::FieldKey, "escape = multiple,"), Equals(R"(escape\ \=\ multiple\,)"));
    }

    TEST_CASE("Escapes Field value string element", "[LineProtocolTest]")
    {
        CHECK_THAT(escapeStringElement(LineProtocol::ElementType::FieldValue, "no_escape"), Equals("no_escape"));
        CHECK_THAT(escapeStringElement(LineProtocol::ElementType::FieldValue, R"(escape"quote)"), Equals(R"(escape\"quote)"));
        CHECK_THAT(escapeStringElement(LineProtocol::ElementType::FieldValue, R"(escape\backslash)"), Equals(R"(escape\\backslash)"));
        CHECK_THAT(escapeStringElement(LineProtocol::ElementType::FieldValue, R"(escape\"both)"), Equals(R"(escape\\\"both)"));
    }

    TEST_CASE("Escapes all element types", "[LineProtocolTest]")
    {
        const auto point = Point{"measurement, "}
                               .addTag("tag,= key", "tag,= value")
                               .addField("field,= key", R"("field\value")")
                               .setTimestamp(ignoreTimestamp);
        const auto lineProtocol = withDefaults();
        const std::string expected{R"(measurement\,\ ,tag\,\=\ key=tag\,\=\ value field\,\=\ key="\"field\\value\"" 54000000)"};
        CHECK_THAT(lineProtocol.format(point), Equals(expected));
    }

    TEST_CASE("Tag and field elements preserve ordinary backslashes and reject ambiguous ones", "[LineProtocolTest]")
    {
        const auto type = GENERATE(LineProtocol::ElementType::TagKey,
                                   LineProtocol::ElementType::TagValue,
                                   LineProtocol::ElementType::FieldKey);
        CAPTURE(static_cast<int>(type));

        CHECK_THAT(escapeStringElement(type, R"(field_k\ey)"), Equals(R"(field_k\ey)"));
        CHECK_THROWS_AS(escapeStringElement(type, R"(trailing\)"), InfluxDBException);
        CHECK_THROWS_AS(escapeStringElement(type, R"(double\\backslash)"), InfluxDBException);
        CHECK_THROWS_AS(escapeStringElement(type, R"(before\,comma)"), InfluxDBException);
        CHECK_THROWS_AS(escapeStringElement(type, R"(before\=equals)"), InfluxDBException);
        CHECK_THROWS_AS(escapeStringElement(type, R"(before\ space)"), InfluxDBException);
        CHECK_THROWS_AS(escapeStringElement(type, R"(a\ b)"), InfluxDBException);
        CHECK_THROWS_AS(escapeStringElement(type, "line\nbreak"), InfluxDBException);
        CHECK_THROWS_AS(escapeStringElement(type, "carriage\rreturn"), InfluxDBException);
    }

    TEST_CASE("Measurement preserves ordinary backslashes and rejects ambiguous ones", "[LineProtocolTest]")
    {
        using Type = LineProtocol::ElementType;

        CHECK_THAT(escapeStringElement(Type::Measurement, R"(meas\ure)"), Equals(R"(meas\ure)"));
        CHECK_THROWS_AS(escapeStringElement(Type::Measurement, R"(before\=equals)"), InfluxDBException);
        CHECK_THROWS_AS(escapeStringElement(Type::Measurement, R"(before\,comma)"), InfluxDBException);
        CHECK_THROWS_AS(escapeStringElement(Type::Measurement, R"(before\ space)"), InfluxDBException);
        CHECK_THROWS_AS(escapeStringElement(Type::Measurement, R"(double\\backslash)"), InfluxDBException);
        CHECK_THROWS_AS(escapeStringElement(Type::Measurement, R"(trailing\)"), InfluxDBException);
    }

    TEST_CASE("String field values escape backslashes and reject newlines", "[LineProtocolTest]")
    {
        using Type = LineProtocol::ElementType;
        CHECK_THAT(escapeStringElement(Type::FieldValue, R"(literal\n)"), Equals(R"(literal\\n)"));
        CHECK_THAT(escapeStringElement(Type::FieldValue, R"(\\)"), Equals(R"(\\\\)"));
        CHECK_THROWS_AS(escapeStringElement(Type::FieldValue, "line\nbreak"), InfluxDBException);
        CHECK_THROWS_AS(escapeStringElement(Type::FieldValue, "carriage\rreturn"), InfluxDBException);
    }

    TEST_CASE("Format rejects invalid elements and points", "[LineProtocolTest]")
    {
        const auto lineProtocol = withDefaults();

        SECTION("Measurement")
        {
            MutablePoint point{"valid"};
            point.addRawField("f", Point::FieldValue{std::int64_t{1}});
            point.setMeasurement("");
            CHECK_THROWS_AS(lineProtocol.format(point), InfluxDBException);
            point.setMeasurement("#comment");
            CHECK_THROWS_AS(lineProtocol.format(point), InfluxDBException);
            point.setMeasurement("bad\nmeasurement");
            CHECK_THROWS_AS(lineProtocol.format(point), InfluxDBException);
        }

        SECTION("Tags")
        {
            const auto point = Point{"m"}
                                   .addTag("bad\nkey", "value")
                                   .addField("f", 1)
                                   .setTimestamp(ignoreTimestamp);
            CHECK_THROWS_AS(lineProtocol.format(point), InfluxDBException);

            const auto valuePoint = Point{"m"}
                                        .addTag("key", "bad\nvalue")
                                        .addField("f", 1)
                                        .setTimestamp(ignoreTimestamp);
            CHECK_THROWS_AS(lineProtocol.format(valuePoint), InfluxDBException);

            MutablePoint rawPoint{"m"};
            rawPoint.addRawField("f", Point::FieldValue{std::int64_t{1}});
            rawPoint.addRawTag("", "value");
            CHECK_THROWS_AS(lineProtocol.format(rawPoint), InfluxDBException);

            MutablePoint rawBackslashPoint{"m"};
            rawBackslashPoint.addRawField("f", Point::FieldValue{std::int64_t{1}});
            rawBackslashPoint.addRawTag("key", "value\\ with space");
            CHECK_THROWS_AS(lineProtocol.format(rawBackslashPoint), InfluxDBException);

            MutablePoint rawSafeBackslashPoint{"m"};
            rawSafeBackslashPoint.addRawField("f", Point::FieldValue{std::int64_t{1}});
            rawSafeBackslashPoint.addRawTag(R"(tag_k\ey)", R"(tag_v\alue)");
            CHECK_NOTHROW(lineProtocol.format(rawSafeBackslashPoint));
        }

        SECTION("Fields")
        {
            const auto point = Point{"m"}
                                   .addField("bad\nkey", 1)
                                   .setTimestamp(ignoreTimestamp);
            CHECK_THROWS_AS(lineProtocol.format(point), InfluxDBException);

            const auto backslashPoint = Point{"m"}
                                            .addField(R"(bad\ key)", 1)
                                            .setTimestamp(ignoreTimestamp);
            CHECK_THROWS_AS(lineProtocol.format(backslashPoint), InfluxDBException);

            const auto safeBackslashPoint = Point{"m"}
                                                .addField(R"(field_k\ey)", 1)
                                                .setTimestamp(ignoreTimestamp);
            CHECK_NOTHROW(lineProtocol.format(safeBackslashPoint));

            const auto valuePoint = Point{"m"}
                                        .addField("key", "bad\nvalue")
                                        .setTimestamp(ignoreTimestamp);
            CHECK_THROWS_AS(lineProtocol.format(valuePoint), InfluxDBException);

            MutablePoint rawPoint{"m"};
            rawPoint.addRawField("", Point::FieldValue{std::int64_t{1}});
            CHECK_THROWS_AS(lineProtocol.format(rawPoint), InfluxDBException);
        }
    }

    TEST_CASE("Measurement with an ordinary backslash is preserved", "[LineProtocolTest]")
    {
        const auto point = Point{R"(meas\ure)"}
                               .addField("f", 1)
                               .setTimestamp(ignoreTimestamp);
        CHECK_THAT(withDefaults().format(point), Equals(R"(meas\ure f=1i 54000000)"));

        const auto ambiguous = Point{R"(meas\ure\=now)"}
                                   .addField("f", 1)
                                   .setTimestamp(ignoreTimestamp);
        CHECK_THROWS_AS(withDefaults().format(ambiguous), InfluxDBException);

        const auto trailing = Point{R"(meas\)"}
                                  .addField("f", 1)
                                  .setTimestamp(ignoreTimestamp);
        CHECK_THROWS_AS(withDefaults().format(trailing), InfluxDBException);
    }

    TEMPLATE_TEST_CASE("Format rejects non-finite floating-point values", "[LineProtocolTest]", double, float)
    {
        const auto value = GENERATE(std::numeric_limits<TestType>::quiet_NaN(),
                                    std::numeric_limits<TestType>::infinity(),
                                    -std::numeric_limits<TestType>::infinity());

        const auto point = Point{"m"}.addField("f", value).setTimestamp(ignoreTimestamp);
        CHECK_THROWS_AS(withDefaults().format(point), InfluxDBException);
    }

    TEST_CASE("Empty tag values from raw state are omitted", "[LineProtocolTest]")
    {
        MutablePoint point{"m"};
        point.addRawField("f", Point::FieldValue{std::int64_t{1}});
        point.addRawTag("empty", "");
        point.addRawTag("", "");
        point.addRawTag("", "dangling-key");
        CHECK_THROWS_AS(withDefaults().format(point), InfluxDBException);

        MutablePoint validPoint{"m"};
        validPoint.addRawField("f", Point::FieldValue{std::int64_t{1}});
        validPoint.addRawTag("empty", "");
        validPoint.addRawTag("", "");
        validPoint.addRawTag("good", "value");
        validPoint.setTimestamp(ignoreTimestamp);
        CHECK_THAT(withDefaults().format(validPoint), Equals("m,good=value f=1i 54000000"));
    }

    TEST_CASE("Empty tag values from Point::addTag are omitted in formatting", "[LineProtocolTest]")
    {
        const auto point = Point{"m"}
                               .addField("f", 1)
                               .addTag("empty", "")
                               .addTag("", "")
                               .addTag("good", "value")
                               .setTimestamp(ignoreTimestamp);
        CHECK_THAT(withDefaults().format(point), Equals("m,good=value f=1i 54000000"));
    }

    TEST_CASE("Field formatting is locale independent", "[LineProtocolTest]")
    {
        [[maybe_unused]] const LocaleGuard guard{std::locale{std::locale::classic(), new GroupingPunct}};
        const auto point = Point{"p"}
                               .addField("int_value", 1234567)
                               .addField("uint_value", static_cast<unsigned int>(1234567))
                               .addField("double_value", 1234.5)
                               .setTimestamp(ignoreTimestamp);
        CHECK_THAT(withDefaults().format(point), Equals("p int_value=1234567i,uint_value=1234567i,double_value=1234.5 54000000"));
    }
}
