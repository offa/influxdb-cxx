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

#include "InfluxDB/InfluxDB.h"
#include <memory>
#include <string>
#include <string_view>

namespace influxdb::test
{
    class V2Database;

    enum class ServerApi
    {
        V1,
        V2
    };

    enum class AuthMode
    {
        None,
        Basic,
        Token
    };

    struct ServerConfig
    {
        ServerApi api;
        AuthMode auth;
        std::string username;
        std::string password;
        std::string token;
        std::string org;
    };

    ServerConfig loadServerConfig();

    class SystemTestServer
    {
    public:
        explicit SystemTestServer(ServerConfig config);
        ~SystemTestServer() noexcept;

        SystemTestServer(const SystemTestServer&) = delete;
        SystemTestServer& operator=(const SystemTestServer&) = delete;
        SystemTestServer(SystemTestServer&&) = delete;
        SystemTestServer& operator=(SystemTestServer&&) = delete;

        void prepare();

        [[nodiscard]] const ServerConfig& config() const noexcept;
        [[nodiscard]] const std::string& runDatabaseName() const noexcept;
        [[nodiscard]] std::unique_ptr<InfluxDB> connect() const;
        [[nodiscard]] std::unique_ptr<InfluxDB> connect(std::string_view database) const;
        [[nodiscard]] std::unique_ptr<InfluxDB> connectThroughFactory() const;

        [[nodiscard]] bool databaseExists(std::string_view name) const;
        void dropDatabase(std::string_view name) const;

    private:
        void remove();

        ServerConfig mConfig;
        std::string mRunDatabase;
        std::unique_ptr<V2Database> mV2Database;
        bool mPrepared{false};
    };

    SystemTestServer& systemTestServer();
}
