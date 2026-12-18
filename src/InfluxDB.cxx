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

#include "InfluxDB/InfluxDB.h"
#include "InfluxDB/InfluxDBException.h"
#include "LineProtocol.h"
#include "QueryParser.h"

namespace influxdb
{
    namespace
    {
        template <class Points>
        std::string formatPoints(const std::string& tags, TimePrecision precision, const Points& points)
        {
            return LineProtocol{tags, precision}.format(points);
        }
    }

    InfluxDB::InfluxDB(std::unique_ptr<Transport> transport)
        : mPointBatch{},
          mIsBatchingActivated{false},
          mBatchSize{0},
          mTransport(std::move(transport)),
          mGlobalTags{},
          timePrecision{TimePrecision::NanoSeconds}
    {
        if (mTransport == nullptr)
        {
            throw InfluxDBException{"Transport must not be nullptr"};
        }
    }

    void InfluxDB::batchOf(std::size_t size)
    {
        if (size == 0)
        {
            throw InfluxDBException{"Batch size must be greater than zero"};
        }
        mBatchSize = size;
        mIsBatchingActivated = true;
    }

    std::size_t InfluxDB::batchSize() const
    {
        return mPointBatch.size();
    }

    void InfluxDB::clearBatch()
    {
        mPointBatch.clear();
    }

    void InfluxDB::flushBatch()
    {
        if (mIsBatchingActivated && !mPointBatch.empty())
        {
            transmit(joinLineProtocolBatch());
            mPointBatch.clear();
        }
    }

    std::string InfluxDB::joinLineProtocolBatch() const
    {
        return formatPoints(mGlobalTags, timePrecision, mPointBatch);
    }


    void InfluxDB::addGlobalTag(std::string_view name, std::string_view value)
    {
        if (value.empty())
        {
            return;
        }
        if (name.empty())
        {
            throw InfluxDBException{"Global tag name must not be empty"};
        }

        // Copy-and-Swap for strong exception guarantee
        std::string updated;
        updated.reserve(mGlobalTags.size() + name.size() + value.size() + 2);
        updated.assign(mGlobalTags);

        if (!updated.empty())
        {
            updated.push_back(',');
        }
        LineProtocol::appendStringElement(updated, LineProtocol::ElementType::TagKey, name);
        updated.push_back('=');
        LineProtocol::appendStringElement(updated, LineProtocol::ElementType::TagValue, value);

        mGlobalTags.swap(updated);
    }

    void InfluxDB::transmit(std::string&& point)
    {
        mTransport->send(std::move(point));
    }

    void InfluxDB::write(Point&& point)
    {
        if (mIsBatchingActivated)
        {
            LineProtocol::validate(point);
            addPointToBatch(std::move(point));
        }
        else
        {
            transmit(formatPoints(mGlobalTags, timePrecision, point));
        }
    }

    void InfluxDB::write(std::vector<Point>&& points)
    {
        if (points.empty())
        {
            return;
        }
        if (mIsBatchingActivated)
        {
            for (const auto& point : points)
            {
                LineProtocol::validate(point);
            }
            for (auto&& point : points)
            {
                addPointToBatch(std::move(point));
            }
        }
        else
        {
            transmit(formatPoints(mGlobalTags, timePrecision, points));
        }
    }

    std::string InfluxDB::execute(const std::string& cmd)
    {
        return mTransport->execute(cmd);
    }

    void InfluxDB::setTimePrecision(TimePrecision precision)
    {
        mTransport->setTimePrecision(precision);
        timePrecision = precision;
    }

    bool InfluxDB::ping()
    {
        return mTransport->ping();
    }

    void InfluxDB::addPointToBatch(Point&& point)
    {
        mPointBatch.emplace_back(std::move(point));

        if (mPointBatch.size() >= mBatchSize)
        {
            flushBatch();
        }
    }

    std::vector<Point> InfluxDB::query(const std::string& query)
    {
        return internal::queryImpl(mTransport->query(query));
    }

    void InfluxDB::createDatabaseIfNotExists()
    {
        mTransport->createDatabase();
    }

}
