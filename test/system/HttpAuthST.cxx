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

#include "SystemTest.h"
#include "InfluxDB/InfluxDBException.h"
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <memory>
#include <string>

namespace influxdb::test
{
    using Catch::Matchers::ContainsSubstring;

    namespace
    {
        enum class AuthStrategy
        {
            FactoryUrl,
            BasicAuthentication
        };

        std::unique_ptr<InfluxDB> makeAuthDb(const std::string& dbName, AuthStrategy strategy, const User& user)
        {
            switch (strategy)
            {
                case AuthStrategy::FactoryUrl:
                    return makeDbWithFactoryUrlAuth(dbName, user);
                case AuthStrategy::BasicAuthentication:
                    return makeDbWithBasicAuth(dbName, user);
            }
            return nullptr;
        }

        void checkShowUsers(InfluxDB& db, const std::string& expectedUser)
        {
            const auto response = db.execute("show users");
            CAPTURE(response, expectedUser);
            CHECK_THAT(response, ContainsSubstring(expectedUser));
        }
    }

    TEST_CASE("Http authentication test", "[HttpAuthTest]")
    {
        SECTION("Unauthenticated request fails")
        {
            auto db = makeClient("st_auth_db");
            CHECK_THROWS_AS(db->execute("show users"), InfluxDBException);
        }

        SECTION("Authenticated user has access")
        {
            const auto user = getUrlUserFromEnv();
            auto db = makeDbWithUrlAuth("st_auth_db", user);
            REQUIRE(db != nullptr);
            checkShowUsers(*db, user.name);
        }
    }

    TEST_CASE("Http authentication methods", "[HttpAuthTest]")
    {
        const auto user = getUserFromEnv();

        const auto [strategyName, strategy] = GENERATE(table<std::string, AuthStrategy>({
            {"FactoryUrl", AuthStrategy::FactoryUrl},
            {"BasicAuthentication", AuthStrategy::BasicAuthentication},
        }));
        CAPTURE(strategyName);

        auto db = makeAuthDb("st_auth_methods", strategy, user);
        REQUIRE(db != nullptr);
        checkShowUsers(*db, user.name);
    }
}
