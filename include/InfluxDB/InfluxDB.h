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

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "InfluxDB/Transport.h"
#include "InfluxDB/Point.h"
#include "InfluxDB/TimePrecision.h"
#include "InfluxDB/influxdb_export.h"

namespace influxdb
{
    class INFLUXDB_EXPORT InfluxDB
    {
    public:
        /// Disable copy constructor
        InfluxDB& operator=(const InfluxDB&) = delete;

        /// Disable copy constructor
        InfluxDB(const InfluxDB&) = delete;

        /// Constructor required valid transport
        explicit InfluxDB(std::unique_ptr<Transport> transport);

        /// Writes a point
        /// \throws InfluxDBException if the point is invalid
        /// \param point
        void write(Point&& point);

        /// Writes a vector of point
        /// \throws InfluxDBException if any point is invalid
        /// \param point
        void write(std::vector<Point>&& points);

        /// Queries InfluxDB database
        std::vector<Point> query(const std::string& query);

        /// Create InfluxDB database if does not exists
        void createDatabaseIfNotExists();

        /// Flushes points batched (this can also happens when buffer is full)
        void flushBatch();

        /// Enables points batching and sets the maximum number of points per batch.
        /// The size counts points, not encoded bytes.
        /// \throws InfluxDBException if size is zero
        /// \param size
        void batchOf(std::size_t size);

        /// Returns current batch size
        std::size_t batchSize() const;

        /// Clears the point batch
        void clearBatch();

        /// Adds a global tag
        /// Empty values are ignored.
        /// If an exception is thrown, the existing global tags are unchanged.
        /// \throws InfluxDBException if the name is empty and the value is not,
        ///         or if either contains a newline or an ambiguous backslash
        /// \param name
        /// \param value
        void addGlobalTag(std::string_view name, std::string_view value);

        /// Executes a command and returns it's response.
        /// \param cmd
        std::string execute(const std::string& cmd);

        /// Sets the timestamp precision
        ///
        /// For non-HTTP transports, configure the receiver to use the same
        /// precision.
        /// \param precision
        void setTimePrecision(TimePrecision precision);

        /// Check instance is up and running
        bool ping();

    private:
        void addPointToBatch(Point&& point);
        std::string joinLineProtocolBatch() const;

        /// line protocol batch to be written
        std::vector<Point> mPointBatch;

        /// Flag stating whether point buffering is enabled
        bool mIsBatchingActivated;

        /// Points batch size
        std::size_t mBatchSize;

        /// Underlying transport UDP/HTTP/Unix socket
        std::unique_ptr<Transport> mTransport;

        /// Transmits string over transport
        void transmit(std::string&& point);

        /// List of global tags
        std::string mGlobalTags;

        TimePrecision timePrecision;
    };

}
