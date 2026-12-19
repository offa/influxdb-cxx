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

#include "V2Database.h"
#include "SystemTestEnvironment.h"
#include "SystemTestWait.h"
#include <cpr/cpr.h>
#include <nlohmann/json.hpp>
#include <chrono>
#include <exception>
#include <format>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace influxdb::test
{
    namespace
    {
        constexpr auto readinessTimeout = std::chrono::seconds{60};

        enum class Method
        {
            Get,
            Post,
            Delete
        };

        [[nodiscard]] cpr::Response request(const std::string& baseUrl, const std::string& token, Method method, const std::string& path, cpr::Parameters parameters = {}, const std::string& body = {})
        {
            cpr::Session session;
            session.SetUrl(cpr::Url{baseUrl + path});
            session.SetParameters(std::move(parameters));
            session.UpdateHeader(cpr::Header{{"Authorization", std::format("Token {}", token)}});
            session.SetTimeout(cpr::Timeout{defaultTimeout});
            session.SetConnectTimeout(cpr::ConnectTimeout{defaultTimeout});

            if (!body.empty())
            {
                session.SetBody(cpr::Body{body});
                session.UpdateHeader(cpr::Header{{"Content-Type", "application/json"}});
            }

            switch (method)
            {
                case Method::Get:
                    return session.Get();
                case Method::Post:
                    return session.Post();
                case Method::Delete:
                    return session.Delete();
            }
            throw std::logic_error{"Unsupported HTTP method"};
        }

        [[nodiscard]] std::string responseDetails(const cpr::Response& response)
        {
            if (response.error)
            {
                return std::format("transport error ({}) {}", static_cast<int>(response.error.code), response.error.message);
            }
            return std::format("HTTP ({}) {} (body: '{}')", response.status_code, response.reason, response.text);
        }

        void requireSuccess(std::string_view action, const cpr::Response& response)
        {
            if (!response.error && cpr::status::is_success(response.status_code))
            {
                return;
            }
            throw std::runtime_error{std::format("InfluxDB 2.x: {} failed with {}", action, responseDetails(response))};
        }

        void requireSuccessOrNotFound(std::string_view action, const cpr::Response& response)
        {
            if (!response.error && response.status_code == 404)
            {
                return;
            }
            requireSuccess(action, response);
        }

        [[nodiscard]] nlohmann::json parseJson(std::string_view action, const std::string& text)
        {
            try
            {
                return nlohmann::json::parse(text);
            }
            catch (const nlohmann::json::exception& error)
            {
                throw std::runtime_error{std::format("InfluxDB 2.x: {} returned invalid JSON: {} (body: '{}')", action, error.what(), text)};
            }
        }

        [[nodiscard]] const nlohmann::json& requireArray(const nlohmann::json& document, std::string_view key, std::string_view action, const std::string& body)
        {
            const auto field = document.find(std::string{key});
            if (field == document.end() || !field->is_array())
            {
                throw std::runtime_error{std::format("InfluxDB 2.x: {} response is missing a '{}' array (body: '{}')", action, key, body)};
            }
            return *field;
        }

        [[nodiscard]] std::string requiredString(const nlohmann::json& object, std::string_view key, std::string_view action, const std::string& body)
        {
            if (const auto field = object.find(std::string{key}); field != object.end() && field->is_string())
            {
                return field->get<std::string>();
            }
            throw std::runtime_error{std::format("InfluxDB 2.x: {} response is missing a string '{}' (body: '{}')", action, key, body)};
        }

        [[nodiscard]] bool isRetryable(const cpr::Response& response)
        {
            if (response.error)
            {
                return true;
            }
            const auto status = response.status_code;
            return status == 404 || status == 408 || status == 429 || status >= 500;
        }
    }

    V2Database::V2Database(std::string baseUrl, std::string token, std::string org, std::string name)
        : mBaseUrl{std::move(baseUrl)},
          mToken{std::move(token)},
          mOrg{std::move(org)},
          mName{std::move(name)}
    {
    }

    V2Database::~V2Database() noexcept
    {
        try
        {
            remove();
        }
        catch (...)
        {
        }
    }

    void V2Database::create()
    {
        mOrgId = resolveOrgId();
        createBucket();
        createMapping();
    }

    std::string V2Database::resolveOrgId()
    {
        auto result = std::string{};
        auto lastDetails = std::string{"no response"};

        const auto ready = waitUntil(readinessTimeout, pollInterval, [&]
                                     {
            const auto response = request(mBaseUrl, mToken, Method::Get, "/api/v2/orgs", cpr::Parameters{{"org", mOrg}});
            if (isRetryable(response))
            {
                lastDetails = responseDetails(response);
                return false;
            }
            requireSuccess("list organizations", response);

            const auto document = parseJson("list organizations", response.text);
            const auto& organizations = requireArray(document, "orgs", "list organizations", response.text);
            for (const auto& organization : organizations)
            {
                const auto name = organization.value("name", std::string{});
                const auto id = organization.value("id", std::string{});
                if (name == mOrg && !id.empty())
                {
                    result = id;
                    return true;
                }
            }
            lastDetails = std::format("organization '{}' was not found (body: '{}')", mOrg, response.text);
            return false; });

        if (!ready)
        {
            throw std::runtime_error{std::format("InfluxDB 2.x at '{}' was not ready within {}s: {}", mBaseUrl, readinessTimeout.count(), lastDetails)};
        }
        return result;
    }

    void V2Database::createBucket()
    {
        const nlohmann::json retentionRule{
            {"type", "expire"},
            {"everySeconds", 0},
        };
        const nlohmann::json payload{
            {"orgID", mOrgId},
            {"name", mName},
            {"retentionRules", nlohmann::json::array({retentionRule})},
        };

        const auto action = std::format("create bucket '{}'", mName);
        const auto response = request(mBaseUrl, mToken, Method::Post, "/api/v2/buckets", {}, payload.dump());
        requireSuccess(action, response);

        const auto document = parseJson(action, response.text);
        mBucketId = requiredString(document, "id", action, response.text);
    }

    void V2Database::createMapping()
    {
        const nlohmann::json payload{
            {"orgID", mOrgId},
            {"bucketID", mBucketId},
            {"database", mName},
            {"retention_policy", "autogen"},
            {"default", true},
        };

        const auto action = std::format("create database mapping for '{}'", mName);
        const auto response = request(mBaseUrl, mToken, Method::Post, "/api/v2/dbrps", {}, payload.dump());
        requireSuccess(action, response);
    }

    std::vector<std::string> V2Database::mappingIds() const
    {
        const auto action = std::format("list database mappings for '{}'", mName);
        const auto response = request(mBaseUrl, mToken, Method::Get, "/api/v2/dbrps", cpr::Parameters{{"orgID", mOrgId}, {"db", mName}});
        requireSuccess(action, response);

        const auto document = parseJson(action, response.text);
        const auto& mappings = requireArray(document, "content", action, response.text);

        std::vector<std::string> ids;
        for (const auto& mapping : mappings)
        {
            if (mapping.value("database", std::string{}) != mName || mapping.value("orgID", std::string{}) != mOrgId)
            {
                continue;
            }
            ids.push_back(requiredString(mapping, "id", action, response.text));
        }
        return ids;
    }

    void V2Database::removeMappings()
    {
        if (mOrgId.empty())
        {
            return;
        }

        for (const auto& id : mappingIds())
        {
            const auto action = std::format("delete database mapping '{}'", id);
            const auto response = request(mBaseUrl, mToken, Method::Delete, "/api/v2/dbrps/" + id, cpr::Parameters{{"orgID", mOrgId}});
            requireSuccessOrNotFound(action, response);
        }
    }

    void V2Database::removeBucket()
    {
        if (mBucketId.empty())
        {
            return;
        }

        const auto action = std::format("delete bucket '{}'", mName);
        const auto response = request(mBaseUrl, mToken, Method::Delete, "/api/v2/buckets/" + mBucketId);
        requireSuccessOrNotFound(action, response);
        mBucketId.clear();
    }

    void V2Database::remove()
    {
        if (mRemoved || mOrgId.empty())
        {
            return;
        }

        std::exception_ptr firstError;
        try
        {
            removeMappings();
        }
        catch (...)
        {
            firstError = std::current_exception();
        }

        try
        {
            removeBucket();
        }
        catch (...)
        {
            if (firstError == nullptr)
            {
                firstError = std::current_exception();
            }
        }

        if (firstError != nullptr)
        {
            std::rethrow_exception(firstError);
        }
        mRemoved = true;
    }
}
