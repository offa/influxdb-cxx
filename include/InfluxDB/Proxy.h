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

#include "InfluxDB/influxdb_export.h"
#include <string>
#include <optional>

namespace influxdb
{
    /// \brief Proxy configuration for transports
    class INFLUXDB_EXPORT Proxy
    {
    public:
        /// \brief Proxy authentication credentials.
        struct Auth
        {
            std::string user;
            std::string password;

            bool operator==(const Auth&) const = default;
        };


        /// \brief Constructs an authenticated proxy configuration.
        /// \param proxy Proxy URL
        /// \param auth Proxy credentials
        Proxy(const std::string& proxy, Auth auth);

        /// \brief Constructs an unauthenticated proxy configuration.
        /// \param proxy Proxy URL
        explicit Proxy(const std::string& proxy);

        /// \brief Returns the configured proxy URL.
        const std::string& getProxy() const noexcept;
        /// \brief Returns the optional proxy authentication.
        std::optional<Auth> getAuthentication() const;

        bool operator==(const Proxy&) const = default;

    private:
        std::string proxy_;
        std::optional<Auth> auth_;
    };
}
