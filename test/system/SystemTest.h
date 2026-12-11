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

#include "InfluxDB/InfluxDBBuilder.h"
#include "InfluxDB/InfluxDBFactory.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace influxdb::test
{
    struct User
    {
        std::string name;
        std::string pass;
    };

    struct SystemTestConfig
    {
        std::string scheme{"http"};
        std::string host;
        std::uint16_t port{8086};
    };

    inline std::optional<std::string> getEnv(const std::string& name)
    {
        if (const auto value = std::getenv(name.c_str()); value != nullptr)
        {
            return value;
        }
        return {};
    }

    inline std::string getConfiguredHost()
    {
        const auto host = getEnv("INFLUXDBCXX_SYSTEMTEST_HOST");
        if (!host || host->empty())
        {
            return "localhost";
        }
        return *host;
    }

    inline const SystemTestConfig& systemTestConfig()
    {
        static const SystemTestConfig config{.host = getConfiguredHost()};
        return config;
    }

    inline User getUserFromEnv()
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

    inline bool hasUnsafeUsernameCharacter(std::string_view value)
    {
        return std::ranges::any_of(value, [](const char character)
                                   { return character == ':' || character == '@' || character == '/' ||
                                            character == '?' || character == '#' ||
                                            std::isspace(static_cast<unsigned char>(character)) != 0; });
    }

    inline bool hasUnsafePasswordCharacter(std::string_view value)
    {
        return std::ranges::any_of(value, [](const char character)
                                   { return character == '@' || character == '/' ||
                                            character == '?' || character == '#' ||
                                            std::isspace(static_cast<unsigned char>(character)) != 0; });
    }

    inline bool urlCredentialsAreSafe(const User& user)
    {
        return !hasUnsafeUsernameCharacter(user.name) && !hasUnsafePasswordCharacter(user.pass);
    }

    inline void ensureUrlCredentialsAreSafe(const User& user)
    {
        if (urlCredentialsAreSafe(user))
        {
            return;
        }
        SKIP("Skipping URL-embedded basic authentication: credentials contain characters that cannot be embedded in a URL (username: ':', '@', '/', '?', '#' or whitespace; password: '@', '/', '?', '#' or whitespace); use InfluxDBBuilder::setBasicAuthentication() instead");
    }

    inline User getUrlUserFromEnv()
    {
        auto user = getUserFromEnv();
        ensureUrlCredentialsAreSafe(user);
        return user;
    }

    inline std::string makeUrl(const std::string& scheme, const std::string& host, std::uint16_t port, const std::string& db, const User& user)
    {
        const auto authString = user.name + ":" + user.pass + "@";
        return scheme + "://" + authString + host + ":" + std::to_string(port) + "?db=" + db;
    }

    inline std::string makeUrl(const std::string& scheme, const std::string& host, std::uint16_t port, const std::string& db)
    {
        return scheme + "://" + host + ":" + std::to_string(port) + "?db=" + db;
    }

    inline std::string makeDatabaseUrl(const std::string& db, const User& user)
    {
        const auto& config = systemTestConfig();
        return makeUrl(config.scheme, config.host, config.port, db, user);
    }

    inline std::string makeDatabaseUrl(const std::string& db)
    {
        const auto& config = systemTestConfig();
        return makeUrl(config.scheme, config.host, config.port, db);
    }

    inline std::unique_ptr<InfluxDB> makeDbAt(const std::string& host, std::uint16_t port, const std::string& db, std::chrono::milliseconds timeout = std::chrono::seconds{10})
    {
        const auto& config = systemTestConfig();
        return InfluxDBBuilder::http(makeUrl(config.scheme, host, port, db))
            .setTimeout(timeout)
            .connect();
    }

    inline std::unique_ptr<InfluxDB> makeClient(const std::string& db)
    {
        return InfluxDBBuilder::http(makeDatabaseUrl(db))
            .setTimeout(std::chrono::seconds{10})
            .connect();
    }

    inline std::unique_ptr<InfluxDB> makeDbWithUrlAuth(const std::string& db, const User& user)
    {
        ensureUrlCredentialsAreSafe(user);
        return InfluxDBBuilder::http(makeDatabaseUrl(db, user))
            .setTimeout(std::chrono::seconds{10})
            .connect();
    }

    inline std::unique_ptr<InfluxDB> makeDbWithFactoryUrlAuth(const std::string& db, const User& user)
    {
        ensureUrlCredentialsAreSafe(user);
        return InfluxDBFactory::Get(makeDatabaseUrl(db, user));
    }

    inline std::unique_ptr<InfluxDB> makeDbWithBasicAuth(const std::string& db, const User& user)
    {
        return InfluxDBBuilder::http(makeDatabaseUrl(db))
            .setBasicAuthentication(user.name, user.pass)
            .setTimeout(std::chrono::seconds{10})
            .connect();
    }

    inline void dropDatabaseIfExists(InfluxDB& db, const std::string& name) noexcept
    {
        try
        {
            db.execute("drop database " + name);
        }
        catch (...)
        {
        }
    }

    class DatabaseFixture
    {
    public:
        DatabaseFixture(std::unique_ptr<InfluxDB> db, std::string name)
            : mDb{std::move(db)}, mName{std::move(name)}
        {
        }

        ~DatabaseFixture() noexcept
        {
            dropDatabaseIfExists(*mDb, mName);
        }

        InfluxDB& operator*() const noexcept
        {
            return *mDb;
        }

        InfluxDB* operator->() const noexcept
        {
            return mDb.get();
        }

        void reset()
        {
            dropDatabaseIfExists(*mDb, mName);
            mDb->createDatabaseIfNotExists();
        }

        void drop() noexcept
        {
            dropDatabaseIfExists(*mDb, mName);
        }

        DatabaseFixture(const DatabaseFixture&) = delete;
        DatabaseFixture& operator=(const DatabaseFixture&) = delete;
        DatabaseFixture(DatabaseFixture&&) = delete;
        DatabaseFixture& operator=(DatabaseFixture&&) = delete;

    private:
        std::unique_ptr<InfluxDB> mDb;
        std::string mName;
    };

    inline DatabaseFixture makeDatabaseFixture(const std::string& dbName)
    {
        return DatabaseFixture{makeClient(dbName), dbName};
    }
}
