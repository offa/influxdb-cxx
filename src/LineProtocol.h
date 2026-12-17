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

#pragma once

#include "InfluxDB/Point.h"
#include "InfluxDB/TimePrecision.h"

#include <concepts>
#include <ranges>
#include <string>
#include <string_view>

namespace influxdb
{
    class LineProtocol
    {
    public:
        LineProtocol(const std::string& tags, TimePrecision precision);

        [[nodiscard]] std::string format(const Point& point) const;

        template <std::ranges::input_range Range>
            requires std::convertible_to<std::ranges::range_reference_t<Range>, const Point&>
        [[nodiscard]] std::string format(Range&& points) const
        {
            std::string lineProtocol;

            bool first{true};
            for (const auto& point : points)
            {
                if (!first)
                {
                    lineProtocol.push_back('\n');
                }
                appendPoint(lineProtocol, point);
                first = false;
            }
            return lineProtocol;
        }

        static void validate(const Point& point);

        enum class ElementType
        {
            Measurement,
            TagKey,
            TagValue,
            FieldKey,
            FieldValue
        };

        static void appendStringElement(std::string& output, ElementType type, std::string_view stringElement);

    private:
        void appendPoint(std::string& output, const Point& point) const;

        std::string globalTags;
        TimePrecision timePrecision;
    };
}
