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
#include "InfluxDB/Proxy.h"
#include "InfluxDB/TimePrecision.h"
#include <chrono>
#include <optional>
#include <string>
#include <variant>
#include <cpr/cpr.h>

namespace influxdb::internal
{
    struct HttpConfig;
}

namespace influxdb::transports
{

    /// \brief HTTP transport
    class HTTP : public Transport
    {
    public:
        /// Constructor
        explicit HTTP(const std::string& url);

        /// Constructor from a parsed HTTP configuration
        explicit HTTP(const ::influxdb::internal::HttpConfig& config);

        HTTP(const HTTP&) = delete;
        HTTP& operator=(const HTTP&) = delete;
        HTTP(HTTP&&) = delete;
        HTTP& operator=(HTTP&&) = delete;

        /// Sends point via HTTP POST
        ///  \throw InfluxDBException	when send fails
        void send(std::string&& lineprotocol) override;

        /// Queries database
        /// \throw InfluxDBException	when query fails
        std::string query(const std::string& query) override;

        /// Execute command
        /// \throw InfluxDBException    when execution fails
        std::string execute(const std::string& cmd) override;

        /// Creates database used at url if it does not exists
        /// \throw InfluxDBException	when HTTP POST fails
        void createDatabase() override;

        /// Enable Basic Authentication
        /// \param user username
        /// \param pass password
        void setBasicAuthentication(const std::string& user, const std::string& pass);

        /// Sets the API token for authentication
        /// \param token API token
        void setAuthToken(const std::string& token);

        /// Sets proxy
        void setProxy(const Proxy& newProxy);

        void setVerifyCertificate(bool verify);
        void setTimeout(std::chrono::milliseconds newTimeout);
        void setTimePrecision(TimePrecision precision) override;
        bool ping() override;

    private:
        enum class Method
        {
            Get,
            Post
        };

        using AuthVariant =
            std::variant<std::monostate, cpr::Authentication, std::string>;

        void configureSession(cpr::Session& session) const;

        cpr::Response perform(
            Method method,
            const std::string& path,
            std::optional<cpr::Parameters> params = std::nullopt,
            std::optional<cpr::Body> body = std::nullopt,
            std::optional<cpr::Header> headers = std::nullopt) const;

        std::string queryText(cpr::Parameters params) const;

        cpr::Response postChecked(
            const std::string& path,
            cpr::Parameters params,
            std::optional<cpr::Body> body = std::nullopt,
            std::optional<cpr::Header> headers = std::nullopt) const;

        cpr::Parameters writeParameters() const;
        cpr::Parameters queryParameters(const std::string& query) const;

        std::string endpointUrl;
        std::string databaseName;
        std::string timePrecision;
        std::chrono::milliseconds timeout{std::chrono::seconds{10}};
        AuthVariant authentication;
        std::optional<Proxy> proxy;
        std::optional<bool> verifyCertificate;
        cpr::ConnectionPool connectionPool;
    };

} // namespace influxdb
