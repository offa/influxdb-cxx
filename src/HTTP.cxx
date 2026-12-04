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

#include "HTTP.h"
#include "InfluxDB/InfluxDBException.h"
#include "UriParser.h"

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
        session.SetTimeout(cpr::Timeout{std::chrono::seconds{10}});
        session.SetConnectTimeout(cpr::ConnectTimeout{std::chrono::seconds{10}});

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

    std::string HTTP::query(const std::string& query)
    {
        session.SetUrl(cpr::Url{endpointUrl + "/query"});

        cpr::Parameters params{{"db", databaseName}, {"q", query}};

        if (!timePrecision.empty())
        {
            params.Add({"precision", timePrecision});
        }
        session.SetParameters(std::move(params));

        const auto response = session.Get();
        checkResponse(response);

        return response.text;
    }

    void HTTP::setBasicAuthentication(const std::string& user, const std::string& pass)
    {
        session.SetAuth(cpr::Authentication{user, pass, cpr::AuthMode::BASIC});
    }

    void HTTP::setAuthToken(const std::string& token)
    {
        session.UpdateHeader(cpr::Header{{"Authorization", "Token " + token}});
    }

    void HTTP::send(std::string&& lineprotocol)
    {
        session.SetUrl(cpr::Url{endpointUrl + "/write"});
        session.UpdateHeader(cpr::Header{{"Content-Type", "text/plain"}});

        cpr::Parameters params{{"db", databaseName}};

        if (!timePrecision.empty())
        {
            params.Add({"precision", timePrecision});
        }
        session.SetParameters(std::move(params));
        session.SetBody(cpr::Body{lineprotocol});

        const auto response = session.Post();
        checkResponse(response);
    }

    void HTTP::setProxy(const Proxy& proxy)
    {
        session.SetProxies(cpr::Proxies{{"http", proxy.getProxy()}, {"https", proxy.getProxy()}});

        if (const auto& auth = proxy.getAuthentication(); auth.has_value())
        {
            session.SetProxyAuth(cpr::ProxyAuthentication{{"http", cpr::EncodedAuthentication{auth->user, auth->password}},
                                                          {"https", cpr::EncodedAuthentication{auth->user, auth->password}}});
        }
    }

    void HTTP::setVerifyCertificate(bool verify)
    {
        session.SetVerifySsl(verify);
    }

    void HTTP::setTimeout(std::chrono::milliseconds timeout)
    {
        session.SetTimeout(timeout);
        session.SetConnectTimeout(timeout);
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
        session.SetUrl(cpr::Url{endpointUrl + "/ping"});

        const auto response = session.Get();
        return response.status_code == cpr::status::HTTP_NO_CONTENT;
    }

    std::string HTTP::execute(const std::string& cmd)
    {
        session.SetUrl(cpr::Url{endpointUrl + "/query"});
        session.SetParameters(cpr::Parameters{{"db", databaseName}, {"q", cmd}});

        const auto response = session.Get();
        checkResponse(response);

        return response.text;
    }

    void HTTP::createDatabase()
    {
        session.SetUrl(cpr::Url{endpointUrl + "/query"});
        session.SetParameters(cpr::Parameters{{"q", "CREATE DATABASE " + quoteIdentifier(databaseName)}});

        const auto response = session.Post();
        checkResponse(response);
    }

} // namespace influxdb
