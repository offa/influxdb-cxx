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
#include "FieldValueFormatter.h"
#include "InfluxDB/InfluxDBException.h"
#include "NumberFormat.h"
#include "Overloaded.h"

#include <algorithm>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <variant>

namespace influxdb
{
    namespace
    {
        using internal::overloaded;

        constexpr bool needsFieldValueEscaping(char c) noexcept
        {
            return c == '"' || c == '\\';
        }

        constexpr bool needsEscaping(LineProtocol::ElementType type, char c)
        {
            switch (type)
            {
                case LineProtocol::ElementType::Measurement:
                    return c == ',' || c == ' ';
                case LineProtocol::ElementType::TagKey:
                case LineProtocol::ElementType::TagValue:
                case LineProtocol::ElementType::FieldKey:
                    return c == ',' || c == '=' || c == ' ';
                case LineProtocol::ElementType::FieldValue:
                    return needsFieldValueEscaping(c);
            }
            return false;
        }

        constexpr std::string_view elementName(LineProtocol::ElementType type)
        {
            switch (type)
            {
                case LineProtocol::ElementType::Measurement:
                    return "measurement";
                case LineProtocol::ElementType::TagKey:
                    return "tag key";
                case LineProtocol::ElementType::TagValue:
                    return "tag value";
                case LineProtocol::ElementType::FieldKey:
                    return "field key";
                case LineProtocol::ElementType::FieldValue:
                    return "string field value";
            }
            return "line protocol element";
        }

        [[noreturn]] void throwElementError(LineProtocol::ElementType type, std::string_view reason)
        {
            throw InfluxDBException{std::format("Line protocol {} {}", elementName(type), reason)};
        }

        struct NonFieldElementPolicy
        {
            LineProtocol::ElementType type;

            void validate(std::string_view value, std::size_t index) const
            {
                const char c = value[index];
                if (c == '\n' || c == '\r')
                {
                    throwElementError(type, "must not contain a newline");
                }
                if (c == '\\')
                {
                    // Preserve a single backslash before a non-special character;
                    // reject ambiguous positions because InfluxDB 1.x and 2.x
                    // interpret runs of backslashes differently.
                    if (index + 1 == value.size())
                    {
                        throwElementError(type, "must not end with a backslash");
                    }

                    const char next = value[index + 1];
                    if (next == '\\' || next == ',' || next == '=' || next == ' ')
                    {
                        throwElementError(type, "must not contain an ambiguous backslash");
                    }
                }
            }

            [[nodiscard]] bool needsEscape(char c) const
            {
                return needsEscaping(type, c);
            }
        };

        struct StringFieldValuePolicy
        {
            void validate(std::string_view value, std::size_t index) const
            {
                const char c = value[index];
                if (c == '\n' || c == '\r')
                {
                    throwElementError(LineProtocol::ElementType::FieldValue, "must not contain a newline");
                }
            }

            [[nodiscard]] bool needsEscape(char c) const
            {
                return needsFieldValueEscaping(c);
            }
        };

        template <class Policy>
        void validateElement(const Policy& policy, std::string_view value)
        {
            for (std::size_t i = 0; i < value.size(); ++i)
            {
                policy.validate(value, i);
            }
        }

        template <class Policy>
        void appendEscaped(std::string& output, std::string_view value, const Policy& policy)
        {
            const std::size_t size = value.size();
            std::size_t chunkStart{0};

            for (std::size_t i = 0; i < size; ++i)
            {
                const char c = value[i];
                policy.validate(value, i);

                if (policy.needsEscape(c))
                {
                    if (i > chunkStart)
                    {
                        output.append(value.data() + chunkStart, i - chunkStart);
                    }
                    output.push_back('\\');
                    output.push_back(c);
                    chunkStart = i + 1;
                }
            }

            if (chunkStart < size)
            {
                output.append(value.data() + chunkStart, size - chunkStart);
            }
        }

        void validateNonFieldElement(LineProtocol::ElementType type, std::string_view value)
        {
            validateElement(NonFieldElementPolicy{type}, value);
        }

        void validateStringFieldValue(std::string_view value)
        {
            validateElement(StringFieldValuePolicy{}, value);
        }

        std::string_view validateStructure(const Point& point)
        {
            const std::string_view measurement = point.getNameView();
            if (measurement.empty())
            {
                throw InfluxDBException{"Measurement must not be empty"};
            }
            if (measurement.starts_with('#'))
            {
                throw InfluxDBException{"Measurement must not start with '#'"};
            }

            const auto& fields = point.getFieldSet();
            if (fields.empty())
            {
                throw InfluxDBException{"Point must have at least one field"};
            }

            for (const auto& [key, value] : point.getTagSet())
            {
                if (value.empty())
                {
                    continue;
                }
                if (key.empty())
                {
                    throw InfluxDBException{"Tag key must not be empty"};
                }
            }

            if (std::any_of(fields.begin(), fields.end(),
                            [](const auto& field)
                            {
                                return field.first.empty();
                            }))
            {
                throw InfluxDBException{"Field key must not be empty"};
            }

            return measurement;
        }

        void appendNonFieldElement(std::string& output, LineProtocol::ElementType type, std::string_view value)
        {
            appendEscaped(output, value, NonFieldElementPolicy{type});
        }

        void appendStringFieldValue(std::string& output, std::string_view value)
        {
            appendEscaped(output, value, StringFieldValuePolicy{});
        }

        struct EscapedFieldValuePolicy
        {
            static void appendFloatingPoint(std::string& output, std::floating_point auto value)
            {
                internal::appendFloatingPoint(output, value);
            }

            static void appendString(std::string& output, const std::string& value)
            {
                output.push_back('"');
                appendStringFieldValue(output, value);
                output.push_back('"');
            }
        };

        void appendFieldValue(std::string& output, const Point::FieldValue& value)
        {
            internal::formatFieldValue(output, value, EscapedFieldValuePolicy{});
        }

        void validateFieldValue(const Point::FieldValue& value)
        {
            std::visit(overloaded{
                           [](const std::floating_point auto& v)
                           { internal::validateFloatingPoint(v); },
                           [](const std::string& v)
                           { validateStringFieldValue(v); },
                           [](const auto&) {},
                       },
                       value);
        }

        template <class Duration>
        void appendTimestampIn(std::string& output, std::chrono::sys_time<std::chrono::nanoseconds> timestamp)
        {
            internal::appendInteger(output, std::chrono::duration_cast<Duration>(timestamp.time_since_epoch()).count());
        }

        void appendTimestamp(std::string& output, TimePrecision precision, std::chrono::sys_time<std::chrono::nanoseconds> timestamp)
        {
            switch (precision)
            {
                case TimePrecision::Hours:
                    appendTimestampIn<std::chrono::hours>(output, timestamp);
                    break;
                case TimePrecision::Minutes:
                    appendTimestampIn<std::chrono::minutes>(output, timestamp);
                    break;
                case TimePrecision::Seconds:
                    appendTimestampIn<std::chrono::seconds>(output, timestamp);
                    break;
                case TimePrecision::MilliSeconds:
                    appendTimestampIn<std::chrono::milliseconds>(output, timestamp);
                    break;
                case TimePrecision::MicroSeconds:
                    appendTimestampIn<std::chrono::microseconds>(output, timestamp);
                    break;
                case TimePrecision::NanoSeconds:
                    appendTimestampIn<std::chrono::nanoseconds>(output, timestamp);
                    break;
            }
        }

    }

    LineProtocol::LineProtocol(const std::string& tags, TimePrecision precision)
        : globalTags(tags),
          timePrecision(precision)
    {
    }

    std::string LineProtocol::format(const Point& point) const
    {
        std::string line;
        appendPoint(line, point);
        return line;
    }

    void LineProtocol::validate(const Point& point)
    {
        const std::string_view measurement = validateStructure(point);

        validateNonFieldElement(ElementType::Measurement, measurement);

        for (const auto& [key, value] : point.getTagSet())
        {
            if (value.empty())
            {
                continue;
            }
            validateNonFieldElement(ElementType::TagKey, key);
            validateNonFieldElement(ElementType::TagValue, value);
        }

        for (const auto& [key, value] : point.getFieldSet())
        {
            validateNonFieldElement(ElementType::FieldKey, key);
            validateFieldValue(value);
        }
    }

    void LineProtocol::appendPoint(std::string& output, const Point& point) const
    {
        const std::string_view measurement = validateStructure(point);

        appendNonFieldElement(output, ElementType::Measurement, measurement);

        if (!globalTags.empty())
        {
            output.push_back(',');
            output.append(globalTags);
        }

        for (const auto& [key, value] : point.getTagSet())
        {
            if (value.empty())
            {
                continue;
            }

            output.push_back(',');
            appendNonFieldElement(output, ElementType::TagKey, key);
            output.push_back('=');
            appendNonFieldElement(output, ElementType::TagValue, value);
        }

        output.push_back(' ');
        bool firstField{true};
        for (const auto& [key, value] : point.getFieldSet())
        {
            if (!firstField)
            {
                output.push_back(',');
            }
            appendNonFieldElement(output, ElementType::FieldKey, key);
            output.push_back('=');
            appendFieldValue(output, value);
            firstField = false;
        }

        output.push_back(' ');
        appendTimestamp(output, timePrecision, point.getTimestamp());
    }

    void LineProtocol::appendStringElement(std::string& output, LineProtocol::ElementType type, std::string_view element)
    {
        if (type == ElementType::FieldValue)
        {
            appendStringFieldValue(output, element);
        }
        else
        {
            appendNonFieldElement(output, type, element);
        }
    }

    std::string LineProtocol::escapeStringElement(LineProtocol::ElementType type, std::string_view element)
    {
        std::string output;
        output.reserve(element.size());
        appendStringElement(output, type, element);
        return output;
    }
}
