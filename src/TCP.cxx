// MIT License
//
// Copyright (c) 2021 Felix Moessbauer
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
/// \author Felix Moessbauer
///

#include "TCP.h"
#include "InfluxDB/InfluxDBException.h"
#include <format>
#include <string>
#include <system_error>

namespace influxdb::transports
{
    TCP::TCP(const std::string& hostname, int port)
    try
        : mSocket(mIoContext)
    {
        asio::ip::tcp::resolver resolver(mIoContext);
        const auto results = resolver.resolve(asio::ip::tcp::v4(),
                                              hostname,
                                              std::to_string(port),
                                              asio::ip::resolver_query_base::passive);
        if (results.empty())
        {
            throw InfluxDBException{"Unable to resolve TCP endpoint"};
        }
        mEndpoint = *results.cbegin();
        mSocket.open(mEndpoint.protocol());
        reconnect();
    }
    catch (const std::system_error& e)
    {
        throw InfluxDBException{std::format("TCP transport: {}", e.what())};
    }

    bool TCP::is_connected() const
    {
        return mSocket.is_open();
    }

    void TCP::reconnect()
    {
        try
        {
            mSocket.connect(mEndpoint);
            mSocket.wait(asio::ip::tcp::socket::wait_write);
        }
        catch (const std::system_error& e)
        {
            throw InfluxDBException{std::format("TCP transport: {}", e.what())};
        }
    }

    void TCP::send(std::string&& message)
    {
        try
        {
            message.append("\n");
            asio::write(mSocket, asio::buffer(message, message.size()));
        }
        catch (const std::system_error& e)
        {
            throw InfluxDBException{std::format("TCP transport: {}", e.what())};
        }
    }

} // namespace influxdb::transports
