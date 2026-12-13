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

#include "HTTP.h"
#include "InfluxDB/InfluxDBException.h"
#include "QueryParser.h"
#include "UriParser.h"
#include <format>

namespace influxdb::transports
{
    namespace
    {
        void checkResponse(const cpr::Response& resp)
        {
            if (resp.error)
            {
                throw InfluxDBException{std::format("Request error: ({}) {}", static_cast<int>(resp.error.code), resp.error.message)};
            }
            if (!cpr::status::is_success(resp.status_code))
            {
                throw InfluxDBException{std::format("Request failed: ({}) {} (message: '{}')", resp.status_code, resp.reason, resp.text)};
            }
        }

        // Quote an InfluxQL identifier so user-controlled names cannot inject statements.
        std::string quoteIdentifier(const std::string& identifier)
        {
            std::string quoted;
            quoted.reserve(identifier.size() + 2);
            quoted.push_back('"');

            for (const char character : identifier)
            {
                if (character == '"' || character == '\\')
                {
                    quoted.push_back('\\');
                }
                quoted.push_back(character);
            }

            quoted.push_back('"');
            return quoted;
        }

    }


    HTTP::HTTP(const std::string& url)
        : HTTP(::influxdb::internal::parseHttpConfig(url))
    {
    }

    HTTP::HTTP(const ::influxdb::internal::HttpConfig& config)
        : endpointUrl(config.endpointUrl), databaseName(config.databaseName)
    {
        switch (config.authentication.type)
        {
            case ::influxdb::internal::AuthenticationType::Basic:
                setBasicAuthentication(config.authentication.username, config.authentication.password);
                break;
            case ::influxdb::internal::AuthenticationType::ApiKey:
                setAuthToken(config.authentication.apiKey);
                break;
            case ::influxdb::internal::AuthenticationType::None:
                break;
        }
    }

    void HTTP::configureSession(cpr::Session& session) const
    {
        session.SetConnectionPool(connectionPool);

        session.SetTimeout(cpr::Timeout{timeout});
        session.SetConnectTimeout(cpr::ConnectTimeout{timeout});

        if (const auto* basic = std::get_if<cpr::Authentication>(&authentication))
        {
            session.SetAuth(*basic);
        }
        else if (const auto* token = std::get_if<std::string>(&authentication))
        {
            session.UpdateHeader(cpr::Header{{"Authorization", std::format("Token {}", *token)}});
        }

        if (proxy)
        {
            session.SetProxies(cpr::Proxies{{"http", proxy->getProxy()}, {"https", proxy->getProxy()}});

            if (const auto& auth = proxy->getAuthentication(); auth.has_value())
            {
                session.SetProxyAuth(cpr::ProxyAuthentication{{"http", cpr::EncodedAuthentication{auth->user, auth->password}},
                                                              {"https", cpr::EncodedAuthentication{auth->user, auth->password}}});
            }
        }

        if (verifyCertificate.has_value())
        {
            session.SetVerifySsl(*verifyCertificate);
        }
    }

    cpr::Response HTTP::perform(
        Method method,
        const std::string& path,
        std::optional<cpr::Parameters> params,
        std::optional<cpr::Body> body,
        std::optional<cpr::Header> headers) const
    {
        cpr::Session session;
        configureSession(session);

        session.SetUrl(cpr::Url{endpointUrl + path});

        if (params)
        {
            session.SetParameters(std::move(*params));
        }

        if (headers)
        {
            session.UpdateHeader(*headers);
        }

        if (body)
        {
            session.SetBody(std::move(*body));
        }

        return method == Method::Post ? session.Post() : session.Get();
    }

    cpr::Parameters HTTP::writeParameters() const
    {
        cpr::Parameters params{{"db", databaseName}};

        if (!timePrecision.empty())
        {
            params.Add({"precision", timePrecision});
        }

        return params;
    }

    cpr::Parameters HTTP::queryParameters(const std::string& query) const
    {
        return cpr::Parameters{{"db", databaseName}, {"q", query}};
    }

    std::string HTTP::queryText(cpr::Parameters params) const
    {
        const auto response = perform(Method::Get, "/query", std::move(params));

        checkResponse(response);
        return response.text;
    }

    cpr::Response HTTP::postChecked(
        const std::string& path,
        cpr::Parameters params,
        std::optional<cpr::Body> body,
        std::optional<cpr::Header> headers) const
    {
        auto response = perform(
            Method::Post,
            path,
            std::move(params),
            std::move(body),
            std::move(headers));

        checkResponse(response);
        return response;
    }

    std::string HTTP::query(const std::string& query)
    {
        return queryText(queryParameters(query));
    }

    void HTTP::setBasicAuthentication(const std::string& user, const std::string& pass)
    {
        authentication = cpr::Authentication{user, pass, cpr::AuthMode::BASIC};
    }

    void HTTP::setAuthToken(const std::string& token)
    {
        authentication = token;
    }

    void HTTP::send(std::string&& lineprotocol)
    {
        postChecked(
            "/write",
            writeParameters(),
            cpr::Body{std::move(lineprotocol)},
            cpr::Header{{"Content-Type", "text/plain"}});
    }

    void HTTP::setProxy(const Proxy& newProxy)
    {
        proxy = newProxy;
    }

    void HTTP::setVerifyCertificate(bool verify)
    {
        verifyCertificate = verify;
    }

    void HTTP::setTimeout(std::chrono::milliseconds newTimeout)
    {
        timeout = newTimeout;
    }

    void HTTP::setTimePrecision(TimePrecision precision)
    {
        switch (precision)
        {
            case TimePrecision::Hours:
                timePrecision = "h";
                break;
            case TimePrecision::Minutes:
                timePrecision = "m";
                break;
            case TimePrecision::Seconds:
                timePrecision = "s";
                break;
            case TimePrecision::MilliSeconds:
                timePrecision = "ms";
                break;
            case TimePrecision::MicroSeconds:
                timePrecision = "u";
                break;
            case TimePrecision::NanoSeconds:
            default:
                timePrecision = "ns";
                break;
        }
    }

    bool HTTP::ping()
    {
        const auto response = perform(Method::Get, "/ping");

        return response.status_code == cpr::status::HTTP_NO_CONTENT;
    }

    std::string HTTP::execute(const std::string& cmd)
    {
        auto text = queryText(queryParameters(cmd));
        internal::checkResponseError(text);
        return text;
    }

    void HTTP::createDatabase()
    {
        const auto response = postChecked(
            "/query",
            cpr::Parameters{
                {"q", std::format("CREATE DATABASE {}", quoteIdentifier(databaseName))}});

        internal::checkResponseError(response.text);
    }

} // namespace influxdb
