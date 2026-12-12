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

#include "UDP.h"
#include "InfluxDB/InfluxDBException.h"
#include <format>
#include <string>
#include <system_error>

namespace influxdb::transports
{

    UDP::UDP(const std::string& hostname, int port)
    try
        : mSocket(mIoContext, asio::ip::udp::endpoint(asio::ip::udp::v4(), 0))
    {
        asio::ip::udp::resolver resolver(mIoContext);
        const auto results = resolver.resolve(asio::ip::udp::v4(),
                                              hostname,
                                              std::to_string(port),
                                              asio::ip::resolver_query_base::passive);
        if (results.empty())
        {
            throw InfluxDBException{"Unable to resolve UDP endpoint"};
        }
        mEndpoint = *results.cbegin();
    }
    catch (const std::system_error& e)
    {
        throw InfluxDBException{std::format("UDP transport: {}", e.what())};
    }

    void UDP::send(std::string&& message)
    {
        try
        {
            mSocket.send_to(asio::buffer(message, message.size()), mEndpoint);
        }
        catch (const std::system_error& e)
        {
            throw InfluxDBException{std::format("UDP transport: {}", e.what())};
        }
    }

    void UDP::setTimePrecision([[maybe_unused]] TimePrecision precision)
    {
    }

} // namespace influxdb::transports
