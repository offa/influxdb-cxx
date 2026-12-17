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

#include "InfluxDB/InfluxDBException.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <string_view>

namespace influxdb::internal
{
    inline std::size_t datagramSizeLimit(int sendBufferSize) noexcept
    {
        constexpr std::size_t maximumDatagramSize = 65507;
        constexpr std::size_t socketOverhead = 64;

        if (sendBufferSize <= 0)
        {
            return maximumDatagramSize;
        }

        const auto bufferSize = static_cast<std::size_t>(sendBufferSize);
        if (bufferSize <= socketOverhead)
        {
            return bufferSize;
        }

        return std::min(maximumDatagramSize, bufferSize - socketOverhead);
    }

    template <class Send>
    void sendDatagramSplit(std::string_view message, std::size_t maxSize, Send&& send)
    {
        if (message.empty())
        {
            send(message);
            return;
        }

        if (maxSize == 0)
        {
            throw InfluxDBException{"Datagram maximum size must not be zero"};
        }

        std::size_t lineStart = 0;
        while (lineStart < message.size())
        {
            const auto newline = message.find('\n', lineStart);
            const auto lineEnd = newline == std::string_view::npos ? message.size() : newline;
            if (lineEnd - lineStart > maxSize)
            {
                throw InfluxDBException{std::format(
                    "Line protocol line exceeds maximum datagram size of {} bytes", maxSize)};
            }

            if (newline == std::string_view::npos)
            {
                break;
            }
            lineStart = newline + 1;
        }

        std::size_t start = 0;
        while (start < message.size())
        {
            if (message.size() - start <= maxSize)
            {
                send(message.substr(start));
                break;
            }

            const auto split = message.rfind('\n', start + maxSize);
            if (split == std::string_view::npos || split < start)
            {
                throw InfluxDBException{std::format(
                    "Line protocol line exceeds maximum datagram size of {} bytes", maxSize)};
            }

            if (split > start)
            {
                send(message.substr(start, split - start));
            }
            start = split + 1;
        }
    }
}
