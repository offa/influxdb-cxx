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

#include "SystemTestServer.h"
#include "SystemTestEnvironment.h"
#include "V2Database.h"
#include "InfluxDB/InfluxDBBuilder.h"
#include "InfluxDB/InfluxDBFactory.h"
#include <format>
#include <stdexcept>
#include <utility>

namespace influxdb::test
{
    namespace
    {
        [[nodiscard]] std::string requiredEnv(std::string_view name)
        {
            const auto value = getEnv(name);
            if (!value || value->empty())
            {
                throw std::runtime_error{std::format("Required configuration '{}' is not set", name)};
            }
            return *value;
        }

        [[nodiscard]] ServerApi configuredApi()
        {
            const auto value = getEnvOrDefault("INFLUXDBCXX_SYSTEMTEST_API", "v1");
            if (value == "v1")
            {
                return ServerApi::V1;
            }
            if (value == "v2")
            {
                return ServerApi::V2;
            }
            throw std::runtime_error{std::format("Invalid INFLUXDBCXX_SYSTEMTEST_API value '{}'", value)};
        }

        [[nodiscard]] AuthMode configuredAuth(ServerApi api)
        {
            const auto fallback = api == ServerApi::V2 ? "token" : "none";
            const auto value = getEnvOrDefault("INFLUXDBCXX_SYSTEMTEST_AUTH", fallback);
            if (value == "none")
            {
                if (api == ServerApi::V2)
                {
                    throw std::runtime_error{"InfluxDB 2.x system tests require token authentication"};
                }
                return AuthMode::None;
            }
            if (value == "basic")
            {
                if (api != ServerApi::V1)
                {
                    throw std::runtime_error{"Basic authentication is only supported by InfluxDB 1.x system tests"};
                }
                return AuthMode::Basic;
            }
            if (value == "token")
            {
                if (api != ServerApi::V2)
                {
                    throw std::runtime_error{"Token authentication is only supported by InfluxDB 2.x system tests"};
                }
                return AuthMode::Token;
            }
            throw std::runtime_error{std::format("Invalid INFLUXDBCXX_SYSTEMTEST_AUTH value '{}'", value)};
        }
    }

    ServerConfig loadServerConfig()
    {
        const auto api = configuredApi();
        auto config = ServerConfig{
            .api = api,
            .auth = configuredAuth(api),
            .username = {},
            .password = {},
            .token = {},
            .org = {},
        };

        if (config.auth == AuthMode::Basic)
        {
            config.username = requiredEnv("INFLUXDBCXX_SYSTEMTEST_USER");
            config.password = requiredEnv("INFLUXDBCXX_SYSTEMTEST_PASSWORD");
        }
        if (config.auth == AuthMode::Token)
        {
            config.token = requiredEnv("INFLUXDBCXX_SYSTEMTEST_TOKEN");
        }
        if (config.api == ServerApi::V2)
        {
            config.org = requiredEnv("INFLUXDBCXX_SYSTEMTEST_ORG");
        }
        return config;
    }

    SystemTestServer::SystemTestServer(ServerConfig config)
        : mConfig{std::move(config)},
          mRunDatabase{uniqueName("db")}
    {
    }

    SystemTestServer::~SystemTestServer() noexcept
    {
        try
        {
            remove();
        }
        catch (...)
        {
        }
    }

    void SystemTestServer::prepare()
    {
        if (mConfig.api == ServerApi::V2)
        {
            mV2Database = std::make_unique<V2Database>(configuredBaseUrl(), mConfig.token, mConfig.org, mRunDatabase);
            mV2Database->create();
        }
        else
        {
            mPrepared = true;
            auto db = connect();
            db->createDatabaseIfNotExists();
            if (!databaseExists(mRunDatabase))
            {
                throw std::runtime_error{std::format("Database '{}' was not created", mRunDatabase)};
            }
        }
    }

    void SystemTestServer::remove()
    {
        if (mConfig.api == ServerApi::V2)
        {
            if (mV2Database)
            {
                mV2Database->remove();
                mV2Database.reset();
            }
            return;
        }

        if (!mPrepared)
        {
            return;
        }
        dropDatabase(mRunDatabase);
        mPrepared = false;
    }

    const ServerConfig& SystemTestServer::config() const noexcept
    {
        return mConfig;
    }

    const std::string& SystemTestServer::runDatabaseName() const noexcept
    {
        return mRunDatabase;
    }

    std::unique_ptr<InfluxDB> SystemTestServer::connect() const
    {
        return connect(mRunDatabase);
    }

    std::unique_ptr<InfluxDB> SystemTestServer::connect(std::string_view database) const
    {
        auto builder = InfluxDBBuilder::http(makeDatabaseUrl(configuredEndpoint(std::string{database})));
        if (mConfig.auth == AuthMode::Basic)
        {
            builder.setBasicAuthentication(mConfig.username, mConfig.password);
        }
        else if (mConfig.auth == AuthMode::Token)
        {
            builder.setAuthToken(mConfig.token);
        }
        return builder.setTimeout(defaultTimeout).connect();
    }

    std::unique_ptr<InfluxDB> SystemTestServer::connectThroughFactory() const
    {
        if (mConfig.auth == AuthMode::Basic)
        {
            const User user{mConfig.username, mConfig.password};
            ensureUrlCredentialsAreSafe(user);
            return InfluxDBFactory::Get(makeDatabaseUrl(configuredEndpoint(mRunDatabase), formatUserInfo(user)));
        }
        if (mConfig.auth == AuthMode::Token)
        {
            ensureUrlTokenIsSafe(mConfig.token);
            return InfluxDBFactory::Get(makeDatabaseUrl(configuredEndpoint(mRunDatabase), mConfig.token));
        }
        return InfluxDBFactory::Get(makeDatabaseUrl(configuredEndpoint(mRunDatabase)));
    }

    bool SystemTestServer::databaseExists(std::string_view name) const
    {
        if (mConfig.api != ServerApi::V1)
        {
            throw std::logic_error{"Database existence is checked through the v2 setup"};
        }
        const auto response = connect()->execute("show databases");
        return response.find(std::format(R"(["{}"])", name)) != std::string::npos;
    }

    void SystemTestServer::dropDatabase(std::string_view name) const
    {
        if (mConfig.api != ServerApi::V1)
        {
            throw std::logic_error{"Database removal is performed by the v2 setup"};
        }
        if (databaseExists(name))
        {
            connect()->execute(std::format("drop database {}", name));
        }
    }

    SystemTestServer& systemTestServer()
    {
        static auto server = []
        {
            auto instance = std::make_unique<SystemTestServer>(loadServerConfig());
            instance->prepare();
            return instance;
        }();
        return *server;
    }

}
