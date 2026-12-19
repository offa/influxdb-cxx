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

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace influxdb::test
{
    struct User
    {
        std::string name;
        std::string pass;
    };

    struct SystemTestConfig
    {
        std::string host;
        std::uint16_t port{8086};
    };

    struct ServerEndpoint
    {
        std::string host;
        std::uint16_t port{8086};
        std::string database;
    };

    inline constexpr auto defaultTimeout = std::chrono::milliseconds{10'000};

    std::optional<std::string> getEnv(std::string_view name);
    std::string getEnvOrDefault(std::string_view name, std::string_view fallback);
    std::uint16_t parsePort(std::string_view value, std::string_view envName);
    const SystemTestConfig& systemTestConfig();

    std::string_view runId();
    std::string uniqueName(std::string_view label);
    ServerEndpoint configuredEndpoint(std::string database);
    std::string configuredBaseUrl();
    std::string makeServerUrl(const ServerEndpoint& endpoint, std::string_view userInfo = {});
    std::string makeDatabaseUrl(const ServerEndpoint& endpoint, std::string_view userInfo = {});
    std::string formatUserInfo(const User& user);

    User getUserFromEnv();
    void ensureUrlCredentialsAreSafe(const User& user);
    void ensureUrlTokenIsSafe(std::string_view token);
}
