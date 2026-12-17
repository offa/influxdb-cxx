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

#include "DatagramSplit.h"
#include "InfluxDB/InfluxDBException.h"
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace influxdb::test
{
    namespace
    {
        std::vector<std::string> split(std::string_view message, std::size_t maxSize)
        {
            std::vector<std::string> chunks;
            internal::sendDatagramSplit(message, maxSize, [&chunks](std::string_view chunk)
                                        { chunks.emplace_back(chunk); });
            return chunks;
        }
    }

    TEST_CASE("Datagram split sends short message unchanged", "[DatagramSplitTest]")
    {
        const std::string message = "p f=1i 1\nq f=2i 2";
        const auto chunks = split(message, 100);

        REQUIRE(chunks.size() == 1);
        CHECK(chunks.front() == message);
    }

    TEST_CASE("Datagram split sends message at exact limit unchanged", "[DatagramSplitTest]")
    {
        const std::string message = "p f=1i 1";
        const auto chunks = split(message, message.size());

        REQUIRE(chunks.size() == 1);
        CHECK(chunks.front() == message);
    }

    TEST_CASE("Datagram split splits multi-line message at point boundaries", "[DatagramSplitTest]")
    {
        const std::string message = "p0 f=0i 0\np1 f=1i 1\np2 f=2i 2";
        const auto chunks = split(message, 20);

        REQUIRE(chunks.size() == 2);
        CHECK(chunks[0] == "p0 f=0i 0\np1 f=1i 1");
        CHECK(chunks[1] == "p2 f=2i 2");
        for (const auto& chunk : chunks)
        {
            CHECK(chunk.size() <= 20);
            CHECK(chunk.back() != '\n');
        }
    }

    TEST_CASE("Datagram split handles line exactly at limit followed by another line", "[DatagramSplitTest]")
    {
        const auto chunks = split("aaaa\nbbbb", 4);

        REQUIRE(chunks.size() == 2);
        CHECK(chunks[0] == "aaaa");
        CHECK(chunks[1] == "bbbb");
    }

    TEST_CASE("Datagram split rejects oversized single line before sending", "[DatagramSplitTest]")
    {
        std::vector<std::string> chunks;
        auto sender = [&chunks](std::string_view chunk)
        {
            chunks.emplace_back(chunk);
        };

        CHECK_THROWS_AS(internal::sendDatagramSplit("too-long", 3, sender), InfluxDBException);
        CHECK(chunks.empty());
    }

    TEST_CASE("Datagram split rejects oversized later line before sending", "[DatagramSplitTest]")
    {
        std::vector<std::string> chunks;
        auto sender = [&chunks](std::string_view chunk)
        {
            chunks.emplace_back(chunk);
        };

        CHECK_THROWS_AS(internal::sendDatagramSplit("ok\nway-too-long", 4, sender), InfluxDBException);
        CHECK(chunks.empty());
    }

    TEST_CASE("Datagram split preserves empty message behavior", "[DatagramSplitTest]")
    {
        const auto chunks = split("", 10);

        REQUIRE(chunks.size() == 1);
        CHECK(chunks.front().empty());
    }

    TEST_CASE("Datagram size limit is bounded by protocol maximum", "[DatagramSplitTest]")
    {
        CHECK(internal::datagramSizeLimit(0) == 65507);
        CHECK(internal::datagramSizeLimit(1000) <= 1000);
        CHECK(internal::datagramSizeLimit(1000) > 0);
        CHECK(internal::datagramSizeLimit(100000) == 65507);
    }
}
