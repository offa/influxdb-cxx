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

#include "CprMock.h"
#include <functional>
#include <utility>

namespace influxdb::test
{
    void SessionState::reset()
    {
        url.clear();
        body.reset();
        headers.clear();
        parameters = cpr::Parameters{};
        timeout.reset();
        connectTimeout.reset();
        appliedConnectionPoolId.reset();
    }

    const std::string& SessionState::currentUrl() const
    {
        return url;
    }

    const std::optional<cpr::Body>& SessionState::currentBody() const
    {
        return body;
    }

    const cpr::Header& SessionState::currentHeaders() const
    {
        return headers;
    }

    const cpr::Parameters& SessionState::currentParameters() const
    {
        return parameters;
    }

    const std::optional<cpr::Timeout>& SessionState::currentTimeout() const
    {
        return timeout;
    }

    const std::optional<cpr::ConnectTimeout>& SessionState::currentConnectTimeout() const
    {
        return connectTimeout;
    }

    const std::optional<std::size_t>& SessionState::currentConnectionPoolId() const
    {
        return appliedConnectionPoolId;
    }

    void SessionState::setUrl(const cpr::Url& requestUrl)
    {
        url = requestUrl.str();
    }

    void SessionState::setBody(const cpr::Body& requestBody)
    {
        body = cpr::Body{requestBody.str()};
    }

    void SessionState::setHeader(const cpr::Header& header)
    {
        headers = header;
    }

    void SessionState::updateHeader(const cpr::Header& header)
    {
        for (const auto& [key, value] : header)
        {
            headers[key] = value;
        }
    }

    void SessionState::setParameters(const cpr::Parameters& requestParameters)
    {
        parameters = requestParameters;
    }

    void SessionState::setTimeout(const cpr::Timeout& requestTimeout)
    {
        timeout = requestTimeout;
    }

    void SessionState::setConnectTimeout(const cpr::ConnectTimeout& requestConnectTimeout)
    {
        connectTimeout = requestConnectTimeout;
    }

    void SessionState::setConnectionPool(const cpr::ConnectionPool& pool)
    {
        appliedConnectionPoolId = std::hash<const cpr::ConnectionPool*>{}(&pool);
    }

    SessionState sessionState;

    void resetSessionState()
    {
        sessionState.reset();
    }
}

namespace cpr
{
    Session::Session()
    {
        influxdb::test::resetSessionState();
    }

    void Session::SetTimeout(const Timeout& timeout)
    {
        influxdb::test::sessionState.setTimeout(timeout);
    }

    void Session::SetConnectTimeout(const ConnectTimeout& timeout)
    {
        influxdb::test::sessionState.setConnectTimeout(timeout);
    }

    void Session::SetConnectionPool(const ConnectionPool& pool)
    {
        influxdb::test::sessionState.setConnectionPool(pool);
    }

    void Session::SetBody(Body&& body)
    {
        influxdb::test::sessionState.setBody(body);
        influxdb::test::sessionMock.SetBody(std::move(body));
    }

    void Session::SetBody(const Body& body)
    {
        influxdb::test::sessionState.setBody(body);
        influxdb::test::sessionMock.SetBody(cpr::Body{body});
    }

    Response Session::Get()
    {
        return influxdb::test::sessionMock.Get();
    }

    Response Session::Post()
    {
        return influxdb::test::sessionMock.Post();
    }

    void Session::SetAuth(const Authentication& auth)
    {
        influxdb::test::sessionMock.SetAuth(auth);
    }

    void Session::SetProxyAuth(ProxyAuthentication&& proxy_auth)
    {
        influxdb::test::sessionMock.SetProxyAuth(std::move(proxy_auth));
    }

    void Session::SetProxyAuth(const ProxyAuthentication& proxy_auth)
    {
        influxdb::test::sessionMock.SetProxyAuth(cpr::ProxyAuthentication{proxy_auth});
    }

    void Session::SetVerifySsl(const VerifySsl& verify)
    {
        influxdb::test::sessionMock.SetVerifySsl(verify);
    }

    void Session::SetParameters(Parameters&& parameters)
    {
        influxdb::test::sessionState.setParameters(parameters);
        influxdb::test::sessionMock.SetParameters(std::move(parameters));
    }

    void Session::SetParameters(const Parameters& parameters)
    {
        influxdb::test::sessionState.setParameters(parameters);
        influxdb::test::sessionMock.SetParameters(cpr::Parameters{parameters});
    }

    void Session::SetProxies(Proxies&& proxies)
    {
        influxdb::test::sessionMock.SetProxies(std::move(proxies));
    }

    void Session::SetProxies(const Proxies& proxies)
    {
        influxdb::test::sessionMock.SetProxies(cpr::Proxies{proxies});
    }

    void Session::SetUrl(const Url& url)
    {
        influxdb::test::sessionState.setUrl(url);
        influxdb::test::sessionMock.SetUrl(url);
    }

    void Session::SetHeader(const Header& header)
    {
        influxdb::test::sessionState.setHeader(header);
        influxdb::test::sessionMock.SetHeader(header);
    }

    void Session::UpdateHeader(const Header& header)
    {
        influxdb::test::sessionState.updateHeader(header);
        influxdb::test::sessionMock.UpdateHeader(header);
    }

}
