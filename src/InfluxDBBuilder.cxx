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

#include "InfluxDB/InfluxDBBuilder.h"
#include "HTTP.h"
#include "UriParser.h"
#include "InfluxDB/InfluxDBException.h"
#include "InfluxDB/Transport.h"
#include <chrono>
#include <utility>

namespace influxdb
{
    struct InfluxDBBuilder::Impl
    {
        explicit Impl(std::unique_ptr<transports::HTTP> httpTransport)
            : transport(std::move(httpTransport))
        {
        }

        std::unique_ptr<transports::HTTP> transport;
    };

    InfluxDBBuilder::InfluxDBBuilder(std::unique_ptr<Impl> state)
        : impl(std::move(state))
    {
    }

    InfluxDBBuilder::InfluxDBBuilder(InfluxDBBuilder&&) noexcept = default;
    InfluxDBBuilder& InfluxDBBuilder::operator=(InfluxDBBuilder&&) noexcept = default;
    InfluxDBBuilder::~InfluxDBBuilder() = default;

    InfluxDBBuilder::Impl& InfluxDBBuilder::requireImpl()
    {
        if (!impl)
        {
            throw InfluxDBException{"InfluxDBBuilder has already been consumed by connect()"};
        }
        return *impl;
    }

    std::unique_ptr<InfluxDB> InfluxDBBuilder::connect()
    {
        auto db = std::make_unique<InfluxDB>(std::move(requireImpl().transport));
        impl.reset();
        return db;
    }

    InfluxDBBuilder& InfluxDBBuilder::setBasicAuthentication(const std::string& user, const std::string& pass)
    {
        requireImpl().transport->setBasicAuthentication(user, pass);
        return *this;
    }

    InfluxDBBuilder& InfluxDBBuilder::setAuthToken(const std::string& token)
    {
        requireImpl().transport->setAuthToken(token);
        return *this;
    }

    InfluxDBBuilder& InfluxDBBuilder::setProxy(const Proxy& proxy)
    {
        requireImpl().transport->setProxy(proxy);
        return *this;
    }

    InfluxDBBuilder& InfluxDBBuilder::setTimeout(std::chrono::milliseconds timeout)
    {
        requireImpl().transport->setTimeout(timeout);
        return *this;
    }

    InfluxDBBuilder& InfluxDBBuilder::setVerifyCertificate(bool verify)
    {
        requireImpl().transport->setVerifyCertificate(verify);
        return *this;
    }

    InfluxDBBuilder InfluxDBBuilder::http(const std::string& url)
    {
        return InfluxDBBuilder{std::make_unique<Impl>(std::make_unique<transports::HTTP>(internal::parseHttpConfig(url)))};
    }
}
