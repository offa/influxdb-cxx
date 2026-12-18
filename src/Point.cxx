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

#include "InfluxDB/Point.h"
#include "InfluxDB/InfluxDBException.h"
#include <chrono>
#include <utility>

namespace influxdb
{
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

    const std::string& Point::getName() const noexcept
    {
        return mMeasurement;
    }

    std::chrono::sys_time<std::chrono::nanoseconds> Point::getTimestamp() const
    {
        return mTimestamp;
    }

    const Point::FieldSet& Point::getFields() const
    {
        return mFields;
    }

    const Point::TagSet& Point::getTags() const
    {
        return mTags;
    }

}
