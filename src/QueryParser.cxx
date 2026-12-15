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

#include "QueryParser.h"
#include "InfluxDB/InfluxDBException.h"
#include <algorithm>
#include <chrono>
#include <format>
#include <iterator>
#include <limits>
#include <sstream>
#include <utility>
#include <nlohmann/json.hpp>
#include <date/date.h>

namespace influxdb::internal
{
    namespace
    {
        std::chrono::sys_time<std::chrono::nanoseconds> parseTimeStamp(const std::string& value)
        {
            std::istringstream timeString{value};
            std::chrono::sys_time<std::chrono::nanoseconds> timeStamp{};

            if (!date::from_stream(timeString, "%FT%T%Z", timeStamp) || timeString.peek() != std::char_traits<char>::eof())
            {
                throw InfluxDBException{std::format("InfluxDB query: invalid timestamp '{}'", value)};
            }

            return timeStamp;
        }

        std::string valueToString(const nlohmann::json& value)
        {
            if (value.is_null())
            {
                return {};
            }

            if (value.is_string())
            {
                return value.get<std::string>();
            }

            return value.dump();
        }

        void addTags(Point& point, const nlohmann::json& series)
        {
            const auto itr = series.find("tags");
            if (itr == series.end() || !itr->is_object())
            {
                return;
            }

            for (const auto& [name, value] : itr->items())
            {
                if (name.empty())
                {
                    continue;
                }

                point.addTag(name, valueToString(value));
            }
        }

        void addValues(Point& point, const nlohmann::json& columns, const nlohmann::json& row)
        {
            const std::size_t count = std::min(columns.size(), row.size());

            for (std::size_t i = 0; i < count; ++i)
            {
                if (!columns[i].is_string())
                {
                    continue;
                }

                const std::string column = columns[i].get<std::string>();
                if (column.empty())
                {
                    continue;
                }

                const nlohmann::json& value = row[i];

                if (column == "time")
                {
                    if (!value.is_string())
                    {
                        throw InfluxDBException{"InfluxDB query: 'time' value is not a string"};
                    }

                    point.setTimestamp(parseTimeStamp(value.get<std::string>()));
                }
                else
                {
                    switch (value.type())
                    {
                        case nlohmann::json::value_t::null:
                            break;
                        case nlohmann::json::value_t::number_unsigned:
                        {
                            // InfluxDB does not encode integer signedness in query JSON.
                            // Store values that fit in long long as signed; use the unsigned type
                            // only for larger nonnegative values.
                            const auto number = value.get<unsigned long long int>();
                            if (number <= static_cast<unsigned long long int>(std::numeric_limits<long long int>::max()))
                            {
                                point.addField(column, static_cast<long long int>(number));
                            }
                            else
                            {
                                point.addField(column, number);
                            }
                            break;
                        }
                        case nlohmann::json::value_t::number_integer:
                            point.addField(column, value.get<long long int>());
                            break;
                        case nlohmann::json::value_t::number_float:
                            point.addField(column, value.get<double>());
                            break;
                        case nlohmann::json::value_t::boolean:
                            point.addField(column, value.get<bool>());
                            break;
                        case nlohmann::json::value_t::string:
                            point.addField(column, value.get<std::string>());
                            break;
                        default:
                            point.addTag(column, valueToString(value));
                            break;
                    }
                }
            }
        }

        std::vector<Point> processSeries(const nlohmann::json& series)
        {
            if (!series.is_object())
            {
                throw InfluxDBException{"InfluxDB query error: 'series' element is not an object"};
            }

            const auto columnsItr = series.find("columns");
            const auto valuesItr = series.find("values");

            if (columnsItr == series.end() || valuesItr == series.end() ||
                !columnsItr->is_array() || !valuesItr->is_array())
            {
                return {};
            }

            std::vector<Point> points;
            for (const auto& row : *valuesItr)
            {
                if (row.is_array())
                {
                    Point point{series.value("name", "")};
                    addTags(point, series);
                    // Only series.tags carry tag metadata. Ungrouped tag columns
                    // are indistinguishable from string fields in the response.
                    addValues(point, *columnsItr, row);
                    points.push_back(std::move(point));
                }
            }
            return points;
        }

        void checkError(const nlohmann::json& obj)
        {
            if (const auto err = obj.find("error"); err != obj.end() && !err->is_null())
            {
                throw InfluxDBException{std::format("InfluxDB error: {}", valueToString(*err))};
            }

            // InfluxDB 2.x reports errors as {"code": "...", "message": "..."}.
            const auto code = obj.find("code");
            const auto message = obj.find("message");
            if (code != obj.end() && code->is_string() && message != obj.end() && message->is_string())
            {
                throw InfluxDBException{std::format("InfluxDB error: {} ({})", message->get<std::string>(), code->get<std::string>())};
            }
        }

        void checkDocumentErrors(const nlohmann::json& document)
        {
            checkError(document);

            if (const auto results = document.find("results"); results != document.end() && results->is_array())
            {
                for (const auto& result : *results)
                {
                    if (result.is_object())
                    {
                        checkError(result);
                    }
                }
            }
        }

    }


    std::vector<Point> queryImpl(const std::string& content)
    {
        try
        {
            const auto document = nlohmann::json::parse(content);
            checkDocumentErrors(document);

            const auto resultsItr = document.find("results");

            if (resultsItr == document.end() || !resultsItr->is_array())
            {
                return {};
            }

            std::vector<Point> points;

            for (const auto& result : *resultsItr)
            {
                if (!result.is_object())
                {
                    continue;
                }

                const auto seriesItr = result.find("series");
                if (seriesItr == result.end() || !seriesItr->is_array())
                {
                    continue;
                }

                for (const auto& series : *seriesItr)
                {
                    auto seriesPoints = processSeries(series);
                    points.reserve(points.size() + seriesPoints.size());
                    points.insert(points.end(), std::make_move_iterator(seriesPoints.begin()), std::make_move_iterator(seriesPoints.end()));
                }
            }
            return points;
        }
        catch (const nlohmann::json::exception& e)
        {
            throw InfluxDBException{std::format("InfluxDB query: JSON parsing failed: {}", e.what())};
        }
    }

    void checkResponseError(const std::string& content)
    {
        if (content.empty())
        {
            return;
        }

        nlohmann::json document;
        try
        {
            document = nlohmann::json::parse(content);
        }
        catch (const nlohmann::json::exception&)
        {
            // execute() returns non-JSON response bodies verbatim.
            return;
        }

        if (!document.is_object())
        {
            return;
        }

        checkDocumentErrors(document);
    }

}
