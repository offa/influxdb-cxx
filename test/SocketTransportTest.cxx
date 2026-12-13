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

#include "SocketTransportFactory.h"
#include "InfluxDB/InfluxDBException.h"
#include <catch2/catch_test_macros.hpp>
#include <string>

namespace influxdb::test
{
    TEST_CASE("UDP transport returns valid transport", "[SocketTransportTest]")
    {
        CHECK(internal::withUdpTransport(internal::Endpoint{}) != nullptr);
    }

    TEST_CASE("Unix socket transport returns valid transport", "[SocketTransportTest]")
    {
        CHECK(internal::withUnixSocketTransport(internal::Endpoint{}) != nullptr);
    }

    TEST_CASE("UDP transport accepts time precision", "[SocketTransportTest]")
    {
        auto udp = internal::withUdpTransport(internal::Endpoint{});
        CHECK_NOTHROW(udp->setTimePrecision(TimePrecision::MilliSeconds));
    }

    TEST_CASE("Unix socket transport accepts time precision", "[SocketTransportTest]")
    {
        auto unix = internal::withUnixSocketTransport(internal::Endpoint{});
        CHECK_NOTHROW(unix->setTimePrecision(TimePrecision::MilliSeconds));
    }

    TEST_CASE("UDP transport throws on create database", "[SocketTransportTest]")
    {
        auto udp = internal::withUdpTransport(internal::Endpoint{});
        CHECK_THROWS_AS(udp->createDatabase(), InfluxDBException);
    }

    TEST_CASE("UDP transport throws on set proxy", "[SocketTransportTest]")
    {
        auto udp = internal::withUdpTransport(internal::Endpoint{});
        CHECK_THROWS_AS(udp->setProxy(Proxy{"udp://should-throw"}), InfluxDBException);
    }

    TEST_CASE("UDP transport throws on execute query", "[SocketTransportTest]")
    {
        auto udp = internal::withUdpTransport(internal::Endpoint{});
        CHECK_THROWS_AS(udp->execute("show databases"), InfluxDBException);
    }

    TEST_CASE("Unix socket transport throws on create database", "[SocketTransportTest]")
    {
        auto unix = internal::withUnixSocketTransport(internal::Endpoint{});
        CHECK_THROWS_AS(unix->createDatabase(), InfluxDBException);
    }

    TEST_CASE("Unix socket transport throws on set proxy", "[SocketTransportTest]")
    {
        auto unix = internal::withUnixSocketTransport(internal::Endpoint{});
        CHECK_THROWS_AS(unix->setProxy(Proxy{"unix:///tmp/should_throw"}), InfluxDBException);
    }

    TEST_CASE("Unix socket transport throws on execute query", "[SocketTransportTest]")
    {
        auto unix = internal::withUnixSocketTransport(internal::Endpoint{});
        CHECK_THROWS_AS(unix->execute("show databases"), InfluxDBException);
    }

    TEST_CASE("UDP transport translates resolution failure", "[SocketTransportTest]")
    {
        internal::Endpoint endpoint;
        endpoint.scheme = internal::Scheme::Udp;
        endpoint.host = std::string(300, 'a');
        endpoint.port = 8086;

        CHECK_THROWS_AS(internal::withUdpTransport(endpoint), InfluxDBException);
    }

    TEST_CASE("TCP transport translates resolution failure", "[SocketTransportTest]")
    {
        internal::Endpoint endpoint;
        endpoint.scheme = internal::Scheme::Tcp;
        endpoint.host = std::string(300, 'a');
        endpoint.port = 8086;

        CHECK_THROWS_AS(internal::withTcpTransport(endpoint), InfluxDBException);
    }

#ifndef _WIN32
    TEST_CASE("Unix socket transport translates invalid path failure", "[SocketTransportTest]")
    {
        internal::Endpoint endpoint;
        endpoint.scheme = internal::Scheme::Unix;
        endpoint.path = "/" + std::string(300, 'x');

        CHECK_THROWS_AS(internal::withUnixSocketTransport(endpoint), InfluxDBException);
    }
#endif

}
