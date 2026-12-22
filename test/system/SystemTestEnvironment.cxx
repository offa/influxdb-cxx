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

#include "SystemTestEnvironment.h"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdlib>
#include <format>
#include <random>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <catch2/catch_test_macros.hpp>

namespace influxdb::test
{
    namespace
    {
        std::string getConfiguredHost()
        {
            return getEnvOrDefault("INFLUXDBCXX_SYSTEMTEST_HOST", "localhost");
        }

        std::uint16_t getConfiguredPort()
        {
            return parsePort(getEnvOrDefault("INFLUXDBCXX_SYSTEMTEST_PORT", "8086"), "INFLUXDBCXX_SYSTEMTEST_PORT");
        }

        bool hasUnsafeUsernameCharacter(std::string_view value)
        {
            return std::ranges::any_of(value, [](const char character)
                                       { return character == ':' || character == '@' || character == '/' ||
                                                character == '?' || character == '#' ||
                                                std::isspace(static_cast<unsigned char>(character)) != 0; });
        }

        bool hasUnsafePasswordCharacter(std::string_view value)
        {
            return std::ranges::any_of(value, [](const char character)
                                       { return character == '@' || character == '/' ||
                                                character == '?' || character == '#' ||
                                                std::isspace(static_cast<unsigned char>(character)) != 0; });
        }

        bool urlCredentialsAreSafe(const User& user)
        {
            return !hasUnsafeUsernameCharacter(user.name) && !hasUnsafePasswordCharacter(user.pass);
        }

        bool urlTokenIsSafe(std::string_view token)
        {
            return !token.empty() && !hasUnsafeUsernameCharacter(token);
        }
    }

    std::optional<std::string> getEnv(std::string_view name)
    {
        if (const auto value = std::getenv(std::string{name}.c_str()); value != nullptr)
        {
            return value;
        }
        return {};
    }

    std::string getEnvOrDefault(std::string_view name, std::string_view fallback)
    {
        if (const auto value = getEnv(name); value && !value->empty())
        {
            return *value;
        }
        return std::string{fallback};
    }

    std::uint16_t parsePort(std::string_view value, std::string_view envName)
    {
        unsigned int port = 0;
        const auto* const begin = value.data();
        const auto* const end = begin + value.size();
        const auto [ptr, ec] = std::from_chars(begin, end, port);

        if (ec != std::errc{} || ptr != end || port == 0 || port > 65535)
        {
            throw std::runtime_error{std::format("Invalid {} value '{}'", envName, value)};
        }

        return static_cast<std::uint16_t>(port);
    }

    const SystemTestConfig& systemTestConfig()
    {
        static const SystemTestConfig config{
            .host = getConfiguredHost(),
            .port = getConfiguredPort()};
        return config;
    }

    std::string_view runId()
    {
        static const std::string id = []
        {
            std::random_device random;
            const auto high = static_cast<std::uint64_t>(random());
            const auto low = static_cast<std::uint64_t>(random());
            return std::format("{:016x}", (high << 32) ^ low);
        }();
        return id;
    }

    std::string uniqueName(std::string_view label)
    {
        return std::format("st_{}_{}", runId(), label);
    }

    ServerEndpoint configuredEndpoint(std::string database)
    {
        const auto& config = systemTestConfig();
        return ServerEndpoint{config.host, config.port, std::move(database)};
    }

    std::string configuredBaseUrl()
    {
        const auto& config = systemTestConfig();
        return makeServerUrl(ServerEndpoint{config.host, config.port, {}});
    }

    std::string makeServerUrl(const ServerEndpoint& endpoint, std::string_view userInfo)
    {
        if (userInfo.empty())
        {
            return std::format("http://{}:{}", endpoint.host, endpoint.port);
        }
        return std::format("http://{}@{}:{}", userInfo, endpoint.host, endpoint.port);
    }

    std::string makeDatabaseUrl(const ServerEndpoint& endpoint, std::string_view userInfo)
    {
        return std::format("{}?db={}", makeServerUrl(endpoint, userInfo), endpoint.database);
    }

    std::string formatUserInfo(const User& user)
    {
        return std::format("{}:{}", user.name, user.pass);
    }

    User getUserFromEnv()
    {
        const auto user = getEnv("INFLUXDBCXX_SYSTEMTEST_USER");
        const auto pass = getEnv("INFLUXDBCXX_SYSTEMTEST_PASSWORD");

        if (!user && !pass)
        {
            SKIP("No authentication configured: 'INFLUXDBCXX_SYSTEMTEST_USER' and 'INFLUXDBCXX_SYSTEMTEST_PASSWORD' not set");
        }
        if (!user)
        {
            FAIL("Authentication is incomplete: 'INFLUXDBCXX_SYSTEMTEST_USER' is not set");
        }
        if (!pass)
        {
            FAIL("Authentication is incomplete: 'INFLUXDBCXX_SYSTEMTEST_PASSWORD' is not set");
        }
        if (user->empty())
        {
            FAIL("Authentication is incomplete: 'INFLUXDBCXX_SYSTEMTEST_USER' is empty");
        }
        if (pass->empty())
        {
            FAIL("Authentication is incomplete: 'INFLUXDBCXX_SYSTEMTEST_PASSWORD' is empty");
        }

        return User{*user, *pass};
    }

    void ensureUrlCredentialsAreSafe(const User& user)
    {
        if (urlCredentialsAreSafe(user))
        {
            return;
        }
        SKIP("Skipping URL-embedded basic authentication: credentials contain characters that cannot be embedded in a URL (username: ':', '@', '/', '?', '#' or whitespace; password: '@', '/', '?', '#' or whitespace); use InfluxDBBuilder::setBasicAuthentication() instead");
    }

    void ensureUrlTokenIsSafe(std::string_view token)
    {
        if (urlTokenIsSafe(token))
        {
            return;
        }
        SKIP("Skipping URL-embedded token authentication: token is empty or contains characters that cannot be embedded in a URL (':', '@', '/', '?', '#' or whitespace); use InfluxDBBuilder::setAuthToken() instead");
    }
}
