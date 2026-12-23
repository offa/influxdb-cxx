// MIT License
//
// Copyright (c) 2020-2026 offa
// Copyright (c) 2019 Adam Wegrzynek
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

#include <concepts>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <chrono>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "InfluxDB/influxdb_export.h"

namespace influxdb
{
    namespace detail
    {
        template <class T>
        using field_integer_input_t = std::remove_cvref_t<T>;

        template <class T>
        concept field_integer_candidate =
            std::integral<field_integer_input_t<T>> &&
            !std::same_as<field_integer_input_t<T>, bool>;

        template <class T>
        concept supported_field_integer =
            field_integer_candidate<T> &&
            !std::same_as<field_integer_input_t<T>, char> &&
            !std::same_as<field_integer_input_t<T>, wchar_t> &&
            !std::same_as<field_integer_input_t<T>, char8_t> &&
            !std::same_as<field_integer_input_t<T>, char16_t> &&
            !std::same_as<field_integer_input_t<T>, char32_t> &&
            (std::numeric_limits<field_integer_input_t<T>>::digits +
                 static_cast<int>(std::is_signed_v<field_integer_input_t<T>>) <=
             std::numeric_limits<std::uint64_t>::digits);

        template <class T>
        concept unsupported_field_integer = field_integer_candidate<T> && !supported_field_integer<T>;
    }

    /// \brief Represents a point
    class INFLUXDB_EXPORT Point
    {
    public:
        /// Field storage uses std::int64_t for signed integers and std::uint64_t
        /// for unsigned values above INT64_MAX. addField normalizes smaller
        /// unsigned inputs to std::int64_t so writes work with InfluxDB 1.8 and
        /// 2.x. Explicitly constructing the std::uint64_t alternative keeps the
        /// value unsigned and writes the line-protocol 'u' suffix, which
        /// requires InfluxDB 2.x. Direct construction from an untyped integer
        /// literal may be ambiguous; prefer addField or an explicitly typed
        /// canonical value.
        using FieldValue = std::variant<std::int64_t, std::uint64_t, double, float, bool, std::string>;
        using FieldSet = std::vector<std::pair<std::string, FieldValue>>;
        using TagSet = std::vector<std::pair<std::string, std::string>>;

        /// Constructs point based on measurement name
        explicit Point(const std::string& measurement);

        /// Adds a tag
        /// Empty values are ignored.
        /// \throws InfluxDBException if the key is empty and the value is not empty
        Point&& addTag(std::string_view key, std::string_view value);

        /// Adds a field
        /// String field values may be empty.
        /// Integer inputs are normalized to std::int64_t when they fit in the
        /// signed 64-bit range, including unsigned inputs, so they are written
        /// in a form supported by InfluxDB 1.8 and 2.x. Unsigned inputs above
        /// std::numeric_limits<std::int64_t>::max() are stored as std::uint64_t
        /// and written unsigned, which requires InfluxDB 2.x.
        /// \throws InfluxDBException if the field key is empty
        Point&& addField(std::string_view name, FieldValue value);

        /// Adds a field from an ordinary integer type.
        /// Excluded character types and types wider than 64 bits are rejected.
        template <class T>
            requires detail::supported_field_integer<T>
        Point&& addField(std::string_view name, T value)
        {
            using Integer = std::remove_cvref_t<T>;

            if constexpr (std::signed_integral<Integer>)
            {
                return addField(name, FieldValue{static_cast<std::int64_t>(value)});
            }
            else
            {
                const auto unsignedValue = static_cast<std::uint64_t>(value);
                if (unsignedValue <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
                {
                    return addField(name, FieldValue{static_cast<std::int64_t>(unsignedValue)});
                }
                return addField(name, FieldValue{unsignedValue});
            }
        }

        template <class T>
            requires detail::unsupported_field_integer<T>
        Point&& addField(std::string_view name, T value) = delete;

        /// Sets custom timestamp
        Point&& setTimestamp(std::chrono::sys_time<std::chrono::nanoseconds> timestamp);

        /// Name getter
        const std::string& getName() const noexcept;

        /// Timestamp getter
        std::chrono::sys_time<std::chrono::nanoseconds> getTimestamp() const;

        /// Fields getter
        const FieldSet& getFields() const;

        /// Tags getter
        const TagSet& getTags() const;

    protected:
        /// A name
        std::string mMeasurement;

        /// A timestamp
        std::chrono::sys_time<std::chrono::nanoseconds> mTimestamp;

        //// Tags
        TagSet mTags;

        //// Fields
        FieldSet mFields;
    };

}
