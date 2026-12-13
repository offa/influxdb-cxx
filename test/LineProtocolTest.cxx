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
#include <charconv>
#include <cmath>
#include <limits>
#include <string>
#include <system_error>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>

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
    }


    TEST_CASE("Empty measurement", "[LineProtocolTest]")
    {
        const auto point = Point{"p0"}.setTimestamp(ignoreTimestamp);
        const auto lineProtocol = withDefaults();
        CHECK_THAT(lineProtocol.format(point), Equals("p0 54000000"));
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
                                                      "uint_field=4294967295u,"
                                                      "ulonglong_field=18446744073709551615u"
                                                      " 54000000"));
    }

    TEST_CASE("Double field values round-trip", "[LineProtocolTest]")
    {
        const auto lineProtocol = withDefaults();

        const auto formatAndParse = [&lineProtocol](double value)
        {
            const auto line = lineProtocol.format(
                Point{"p"}.addField("value", value).setTimestamp(ignoreTimestamp));
            const std::string prefix{"p value="};
            const std::string suffix{" 54000000"};

            REQUIRE_THAT(line, StartsWith(prefix));
            REQUIRE_THAT(line, EndsWith(suffix));

            const auto number = line.substr(prefix.size(), line.size() - prefix.size() - suffix.size());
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
            return number;
        };

        CHECK(formatAndParse(1e-300) != "0");
        formatAndParse(std::numeric_limits<double>::min());
        formatAndParse(std::numeric_limits<double>::denorm_min());
        formatAndParse(std::numeric_limits<double>::max());
        CHECK(formatAndParse(0.1) == "0.1");
        CHECK(formatAndParse(3.859) == "3.859");
        CHECK(formatAndParse(-0.0) == "-0");
        formatAndParse(123456789.0);
        // A line-protocol float has no 'i' suffix, so "1" remains a float.
        CHECK(formatAndParse(1.0) == "1");
    }

    TEST_CASE("Float field values round-trip", "[LineProtocolTest]")
    {
        const auto lineProtocol = withDefaults();

        const auto formatAndParse = [&lineProtocol](float value)
        {
            const auto line = lineProtocol.format(Point{"p"}.addField("value", value).setTimestamp(ignoreTimestamp));
            const std::string prefix{"p value="};
            const std::string suffix{" 54000000"};

            REQUIRE_THAT(line, StartsWith(prefix));
            REQUIRE_THAT(line, EndsWith(suffix));

            const auto number = line.substr(prefix.size(), line.size() - prefix.size() - suffix.size());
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
            return number;
        };

        CHECK(formatAndParse(3.141592f) == "3.141592");
        formatAndParse(1.2345e-34f);
        formatAndParse(555.5555f);
        formatAndParse(std::numeric_limits<float>::min());
        formatAndParse(std::numeric_limits<float>::denorm_min());
        formatAndParse(std::numeric_limits<float>::max());
        CHECK(formatAndParse(1.0f) == "1");
        CHECK(formatAndParse(-0.0f) == "-0");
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
        CHECK_THAT(s.format(Point{"p"}.setTimestamp(t)), Equals(R"(p 15)"));

        const LineProtocol milli{{}, TimePrecision::MilliSeconds};
        CHECK_THAT(milli.format(Point{"p"}.setTimestamp(t)), Equals(R"(p 15000)"));

        const LineProtocol micro{{}, TimePrecision::MicroSeconds};
        CHECK_THAT(micro.format(Point{"p"}.setTimestamp(t)), Equals(R"(p 15000000)"));

        const LineProtocol nano{{}, TimePrecision::NanoSeconds};
        CHECK_THAT(nano.format(Point{"p"}.setTimestamp(t)), Equals(R"(p 15000000000)"));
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

    TEST_CASE("Escapes Measurement string element", "[LineProtocolTest]")
    {
        // Measurement must escape comma and space characters
        CHECK_THAT(LineProtocol::EscapeStringElement(LineProtocol::ElementType::Measurement, "no_escape"),
                   Equals("no_escape"));
        CHECK_THAT(LineProtocol::EscapeStringElement(LineProtocol::ElementType::Measurement, "escape space"),
                   Equals(R"(escape\ space)"));
        CHECK_THAT(LineProtocol::EscapeStringElement(LineProtocol::ElementType::Measurement, "escape,comma"),
                   Equals(R"(escape\,comma)"));
        CHECK_THAT(LineProtocol::EscapeStringElement(LineProtocol::ElementType::Measurement, "escape, multiple"),
                   Equals(R"(escape\,\ multiple)"));
    }

    TEST_CASE("Escapes Tag key string element", "[LineProtocolTest]")
    {
        // Tag key must escape comma, equals sign and space characters
        CHECK_THAT(LineProtocol::EscapeStringElement(LineProtocol::ElementType::TagKey, "no_escape"),
                   Equals("no_escape"));
        CHECK_THAT(LineProtocol::EscapeStringElement(LineProtocol::ElementType::TagKey, "escape,comma"),
                   Equals(R"(escape\,comma)"));
        CHECK_THAT(LineProtocol::EscapeStringElement(LineProtocol::ElementType::TagKey, "escape space"),
                   Equals(R"(escape\ space)"));
        CHECK_THAT(LineProtocol::EscapeStringElement(LineProtocol::ElementType::TagKey, "escape=equal"),
                   Equals(R"(escape\=equal)"));
        CHECK_THAT(LineProtocol::EscapeStringElement(LineProtocol::ElementType::TagKey, "escape = multiple,"),
                   Equals(R"(escape\ \=\ multiple\,)"));
    }

    TEST_CASE("Escapes Tag value string element", "[LineProtocolTest]")
    {
        // Tag value must escape comma, equals sign and space characters
        CHECK_THAT(LineProtocol::EscapeStringElement(LineProtocol::ElementType::TagValue, "no_escape"),
                   Equals("no_escape"));
        CHECK_THAT(LineProtocol::EscapeStringElement(LineProtocol::ElementType::TagValue, "escape,comma"),
                   Equals(R"(escape\,comma)"));
        CHECK_THAT(LineProtocol::EscapeStringElement(LineProtocol::ElementType::TagValue, "escape space"),
                   Equals(R"(escape\ space)"));
        CHECK_THAT(LineProtocol::EscapeStringElement(LineProtocol::ElementType::TagValue, "escape=equal"),
                   Equals(R"(escape\=equal)"));
        CHECK_THAT(LineProtocol::EscapeStringElement(LineProtocol::ElementType::TagValue, "escape = multiple,"),
                   Equals(R"(escape\ \=\ multiple\,)"));
    }

    TEST_CASE("Escapes Field key string element", "[LineProtocolTest]")
    {
        // Field key must escape comma, equals sign and space characters
        CHECK_THAT(LineProtocol::EscapeStringElement(LineProtocol::ElementType::FieldKey, "no_escape"),
                   Equals("no_escape"));
        CHECK_THAT(LineProtocol::EscapeStringElement(LineProtocol::ElementType::FieldKey, "escape,comma"),
                   Equals(R"(escape\,comma)"));
        CHECK_THAT(LineProtocol::EscapeStringElement(LineProtocol::ElementType::FieldKey, "escape space"),
                   Equals(R"(escape\ space)"));
        CHECK_THAT(LineProtocol::EscapeStringElement(LineProtocol::ElementType::FieldKey, "escape=equal"),
                   Equals(R"(escape\=equal)"));
        CHECK_THAT(LineProtocol::EscapeStringElement(LineProtocol::ElementType::FieldKey, "escape = multiple,"),
                   Equals(R"(escape\ \=\ multiple\,)"));
    }

    TEST_CASE("Escapes Field value string element", "[LineProtocolTest]")
    {
        // Field value must escape double quote and backslash characters
        CHECK_THAT(LineProtocol::EscapeStringElement(LineProtocol::ElementType::FieldValue, "no_escape"),
                   Equals("no_escape"));
        CHECK_THAT(LineProtocol::EscapeStringElement(LineProtocol::ElementType::FieldValue, R"(escape"quote)"),
                   Equals(R"(escape\"quote)"));
        CHECK_THAT(LineProtocol::EscapeStringElement(LineProtocol::ElementType::FieldValue, R"(escape\backslash)"),
                   Equals(R"(escape\\backslash)"));
        CHECK_THAT(LineProtocol::EscapeStringElement(LineProtocol::ElementType::FieldValue, R"(escape\"both)"),
                   Equals(R"(escape\\\"both)"));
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
}
