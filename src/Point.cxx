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

///
/// \author Adam Wegrzynek <adam.wegrzynek@cern.ch>
///

#include "InfluxDB/Point.h"
#include "FieldValueFormatter.h"
#include "InfluxDB/InfluxDBException.h"
#include "NumberFormat.h"
#include <chrono>
#include <concepts>
#include <utility>

namespace influxdb
{
    namespace
    {
        struct RawFieldValuePolicy
        {
            static void appendFloatingPoint(std::string& output, std::floating_point auto value)
            {
                internal::appendFloatingPointUnchecked(output, value);
            }

            static void appendString(std::string& output, const std::string& value)
            {
                output.push_back('"');
                output.append(value);
                output.push_back('"');
            }
        };

        template <class Entries, class AppendValue>
        std::string joinKeyValueEntries(const Entries& entries, AppendValue appendValue)
        {
            std::string output;
            bool first{true};

            for (const auto& [key, value] : entries)
            {
                if (!first)
                {
                    output.push_back(',');
                }
                output.append(key);
                output.push_back('=');
                appendValue(output, value);
                first = false;
            }

            return output;
        }
    }

    Point::Point(const std::string& measurement)
        : mMeasurement(measurement),
          mTimestamp(std::chrono::system_clock::now())
    {
    }

    Point&& Point::addField(std::string_view name, Point::FieldValue value)
    {
        if (name.empty())
        {
            throw InfluxDBException{"Field key must not be empty"};
        }

        mFields.emplace_back(name, std::move(value));
        return std::move(*this);
    }

    Point&& Point::addTag(std::string_view key, std::string_view value)
    {
        if (value.empty())
        {
            return std::move(*this);
        }
        if (key.empty())
        {
            throw InfluxDBException{"Tag key must not be empty"};
        }

        mTags.emplace_back(key, value);
        return std::move(*this);
    }

    Point&& Point::setTimestamp(std::chrono::sys_time<std::chrono::nanoseconds> timestamp)
    {
        mTimestamp = timestamp;
        return std::move(*this);
    }

    std::string Point::getName() const
    {
        return mMeasurement;
    }

    std::string_view Point::getNameView() const noexcept
    {
        return mMeasurement;
    }

    std::chrono::sys_time<std::chrono::nanoseconds> Point::getTimestamp() const
    {
        return mTimestamp;
    }

    std::string Point::getFields() const
    {
        return joinKeyValueEntries(
            mFields,
            [](std::string& output, const Point::FieldValue& value)
            { internal::formatFieldValue(output, value, RawFieldValuePolicy{}); });
    }

    const Point::FieldSet& Point::getFieldSet() const
    {
        return mFields;
    }

    std::string Point::getTags() const
    {
        return joinKeyValueEntries(mTags, [](std::string& output, const std::string& value)
                                   { output.append(value); });
    }

    const Point::TagSet& Point::getTagSet() const
    {
        return mTags;
    }

} // namespace influxdb
