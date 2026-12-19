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
#include "InfluxDB/InfluxDBBuilder.h"
#include "InfluxDB/InfluxDBException.h"
#include "InfluxDB/InfluxDBFactory.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <memory>
#include <string>

namespace influxdb::test
{
    using Catch::Matchers::ContainsSubstring;

    namespace
    {
        void checkShowUsers(InfluxDB& db, const std::string& expectedUser)
        {
            const auto response = db.execute("show users");
            CAPTURE(response, expectedUser);
            CHECK_THAT(response, ContainsSubstring(expectedUser));
        }
    }

    TEST_CASE("Http authentication test", "[HttpAuthTest]")
    {
        const auto user = getUserFromEnv();

        SECTION("Unauthenticated request fails")
        {
            auto builder = InfluxDBBuilder::http(makeDatabaseUrl(configuredEndpoint("st_auth_db")));
            auto db = builder.setTimeout(defaultTimeout).connect();
            CHECK_THROWS_AS(db->execute("show users"), InfluxDBException);
        }

        SECTION("Authenticated user has access")
        {
            ensureUrlCredentialsAreSafe(user);
            auto builder = InfluxDBBuilder::http(makeDatabaseUrl(configuredEndpoint("st_auth_db"), formatUserInfo(user)));
            auto db = builder.setTimeout(defaultTimeout).connect();
            checkShowUsers(*db, user.name);
        }
    }

    TEST_CASE("Http authentication methods", "[HttpAuthTest]")
    {
        const auto user = getUserFromEnv();

        enum class AuthenticationMethod
        {
            FactoryUrl,
            BasicAuthentication
        };

        const auto [strategyName, method] = GENERATE(table<std::string, AuthenticationMethod>({
            {"FactoryUrl", AuthenticationMethod::FactoryUrl},
            {"BasicAuthentication", AuthenticationMethod::BasicAuthentication},
        }));
        CAPTURE(strategyName);

        auto db = [&]() -> std::unique_ptr<InfluxDB>
        {
            const auto endpoint = configuredEndpoint("st_auth_methods");
            if (method == AuthenticationMethod::FactoryUrl)
            {
                ensureUrlCredentialsAreSafe(user);
                return InfluxDBFactory::Get(makeDatabaseUrl(endpoint, formatUserInfo(user)));
            }

            auto builder = InfluxDBBuilder::http(makeDatabaseUrl(endpoint));
            builder.setBasicAuthentication(user.name, user.pass);
            return builder.setTimeout(defaultTimeout).connect();
        }();
        checkShowUsers(*db, user.name);
    }
}
