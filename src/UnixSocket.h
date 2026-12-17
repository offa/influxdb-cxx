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
/// \author Adam Wegrzynek
///

#pragma once

#include "InfluxDB/Transport.h"

#include <asio.hpp>
#include <cstddef>
#include <string>

namespace influxdb::transports
{

    /// \brief Unix datagram socket transport
    class UnixSocket : public Transport
    {
    public:
        explicit UnixSocket(const std::string& socketPath);

        /// \param message   r-value string formated
        void send(std::string&& message) override;

    private:
        /// Asio I/O functionality
        asio::io_context mIoContext;
#if defined(ASIO_HAS_LOCAL_SOCKETS) && !defined(_WIN32)
        /// Unix socket
        asio::local::datagram_protocol::socket mSocket;

        /// Unix endpoint
        asio::local::datagram_protocol::endpoint mEndpoint;

        /// Maximum payload size per datagram
        std::size_t mMaxDatagramSize;
#endif // defined(ASIO_HAS_LOCAL_SOCKETS) && !defined(_WIN32)
    };

} // namespace influxdb::transports
