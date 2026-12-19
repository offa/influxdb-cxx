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

#include "InfluxDB/InfluxDB.h"
#include "InfluxDB/Point.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace influxdb::test
{
    inline const Point::FieldValue* findField(const Point& point, std::string_view name)
    {
        const auto& fields = point.getFields();
        const auto found = std::ranges::find_if(fields, [name](const auto& field)
                                                { return field.first == name; });
        return found == fields.end() ? nullptr : &found->second;
    }

    inline std::optional<std::string> findTag(const Point& point, std::string_view name)
    {
        const auto& tags = point.getTags();
        const auto found = std::ranges::find_if(tags, [name](const auto& tag)
                                                { return tag.first == name; });
        if (found == tags.end())
        {
            return {};
        }
        return found->second;
    }

    template <typename T>
    const T& requireField(const Point& point, std::string_view key)
    {
        const auto* value = findField(point, key);
        CAPTURE(key);
        REQUIRE(value != nullptr);
        REQUIRE(std::holds_alternative<T>(*value));
        return std::get<T>(*value);
    }

    template <typename T>
    void checkField(const Point& point, std::string_view key, const T& expected)
    {
        CHECK(requireField<T>(point, key) == expected);
    }

    inline void checkDoubleField(const Point& point, std::string_view key, double expected)
    {
        CHECK_THAT(requireField<double>(point, key), Catch::Matchers::WithinULP(expected, 0));
    }

    inline std::size_t countPoints(InfluxDB& db, std::string_view measurement)
    {
        return db.query(std::format(R"(select * from "{}")", measurement)).size();
    }
}
