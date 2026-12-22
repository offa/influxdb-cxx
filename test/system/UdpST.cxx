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

#include "PointTestSupport.h"
#include "SystemTestEnvironment.h"
#include "SystemTestWait.h"
#include "InfluxDB/InfluxDBBuilder.h"
#include "InfluxDB/InfluxDBException.h"
#include "InfluxDB/InfluxDBFactory.h"
#include "InfluxDB/Point.h"
#include "InfluxDB/TimePrecision.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <format>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

namespace influxdb::test
{
    namespace
    {
        using namespace std::chrono_literals;

        constexpr std::size_t maxDatagramSize = 65507;
        constexpr std::size_t portableMaxPayloadSize = 1024;
        constexpr auto splitThreshold = maxDatagramSize + 1024;
        constexpr auto visibilityTimeout = 15s;
        constexpr auto readinessTimeout = 30s;
        constexpr std::int64_t timestampBase = 1'700'000'000'000'000'000;

        struct UdpConfig
        {
            std::uint16_t udpPort;
            std::string database;
        };

        struct PointSpec
        {
            std::size_t sequence;
            std::size_t payloadSize;
        };

        UdpConfig loadConfig()
        {
            return UdpConfig{
                .udpPort = parsePort(getEnvOrDefault("INFLUXDBCXX_SYSTEMTEST_UDP_PORT", "8089"), "INFLUXDBCXX_SYSTEMTEST_UDP_PORT"),
                .database = getEnvOrDefault("INFLUXDBCXX_SYSTEMTEST_UDP_DATABASE", "st_udp")};
        }

        std::unique_ptr<InfluxDB> makeUdpClient(const UdpConfig& config)
        {
            auto db = InfluxDBFactory::Get(std::format("udp://{}:{}", systemTestConfig().host, config.udpPort));
            db->setTimePrecision(TimePrecision::NanoSeconds);
            return db;
        }

        std::unique_ptr<InfluxDB> makeHttpClient(const UdpConfig& config)
        {
            auto builder = InfluxDBBuilder::http(makeDatabaseUrl(configuredEndpoint(config.database)));
            return builder.setTimeout(defaultTimeout).connect();
        }

        std::chrono::sys_time<std::chrono::nanoseconds> timestampFor(std::size_t sequence)
        {
            return std::chrono::sys_time<std::chrono::nanoseconds>{std::chrono::nanoseconds{timestampBase + static_cast<std::int64_t>(sequence)}};
        }

        Point makePoint(const std::string& measurement, PointSpec spec)
        {
            Point point{measurement};
            point.addTag("seq", std::to_string(spec.sequence));
            point.addField("value", static_cast<long long int>(spec.sequence));
            if (spec.payloadSize > 0)
            {
                point.addField("payload", std::string(spec.payloadSize, static_cast<char>('a' + (spec.sequence % 26))));
            }
            point.setTimestamp(timestampFor(spec.sequence));
            return point;
        }

        std::vector<Point> makePoints(const std::string& measurement, std::span<const PointSpec> specs)
        {
            std::vector<Point> points;
            points.reserve(specs.size());
            for (const auto& spec : specs)
            {
                points.push_back(makePoint(measurement, spec));
            }
            return points;
        }

        void requirePayloadWouldSplit(std::span<const PointSpec> specs)
        {
            const auto textBytes = [](const PointSpec& spec)
            { return spec.payloadSize; };
            const auto total = std::accumulate(specs.begin(), specs.end(), std::size_t{0}, [&](std::size_t sum, const PointSpec& spec)
                                               { return sum + textBytes(spec); });
            REQUIRE(total > splitThreshold);
            REQUIRE(std::ranges::all_of(specs, [](const PointSpec& spec)
                                        { return spec.payloadSize > 0 && spec.payloadSize <= portableMaxPayloadSize; }));
        }

        bool databaseExists(InfluxDB& http, const std::string& name)
        {
            const auto response = http.execute("show databases");
            return response.find(std::format(R"(["{}"])", name)) != std::string::npos;
        }

        void waitForHttp(InfluxDB& http)
        {
            auto lastError = std::string{"no query response"};
            const auto ready = waitUntil(readinessTimeout, pollInterval, [&]
                                         {
                try
                {
                    return !http.execute("SHOW DATABASES").empty();
                }
                catch (const std::exception& error)
                {
                    lastError = error.what();
                    return false;
                } });
            if (!ready)
            {
                throw std::runtime_error{std::format("InfluxDB HTTP endpoint did not become ready: {}", lastError)};
            }
        }

        void requireDatabase(InfluxDB& http, const UdpConfig& config)
        {
            const auto ready = waitUntil(readinessTimeout, pollInterval, [&]
                                         {
                try
                {
                    return databaseExists(http, config.database);
                }
                catch (const std::exception&)
                {
                    return false;
                } });
            if (!ready)
            {
                throw std::runtime_error{std::format("The UDP system test requires a writable database '{}'", config.database)};
            }
        }

        void waitForUdp(const UdpConfig& config, InfluxDB& http)
        {
            auto udp = makeUdpClient(config);
            const auto probe = uniqueName("probe");
            std::size_t attempt = 0;
            const auto ready = waitUntil(readinessTimeout, 200ms, [&]
                                         {
                try
                {
                    udp->write(makePoint(probe, {attempt++, 0}));
                    return !http.query(std::format(R"(SELECT * FROM "{}")", probe)).empty();
                }
                catch (const std::exception&)
                {
                    return false;
                } });
            if (!ready)
            {
                throw std::runtime_error{std::format("InfluxDB UDP endpoint did not become ready for database '{}'", config.database)};
            }
        }

        const UdpConfig& readyUdpConfig()
        {
            static const UdpConfig config = []
            {
                const auto loaded = loadConfig();
                auto http = makeHttpClient(loaded);
                waitForHttp(*http);
                http->createDatabaseIfNotExists();
                requireDatabase(*http, loaded);
                waitForUdp(loaded, *http);
                return loaded;
            }();
            return config;
        }

        class UdpTestFixture
        {
        protected:
            UdpTestFixture()
                : http{makeHttpClient(readyUdpConfig())},
                  udp{makeUdpClient(readyUdpConfig())}
            {
            }

            std::unique_ptr<InfluxDB> http;
            std::unique_ptr<InfluxDB> udp;
        };

        std::vector<Point> queryMeasurement(InfluxDB& http, std::string_view measurement)
        {
            return http.query(std::format(R"(SELECT * FROM "{}" GROUP BY *)", measurement));
        }

        std::optional<std::size_t> parseSequence(const Point& row)
        {
            const auto text = findTag(row, "seq");
            if (!text)
            {
                return {};
            }

            std::size_t sequence = 0;
            const auto* const begin = text->data();
            const auto* const end = begin + text->size();
            const auto [ptr, ec] = std::from_chars(begin, end, sequence);
            return ec == std::errc{} && ptr == end ? std::optional{sequence} : std::nullopt;
        }

        bool sequencesPresent(std::span<const Point> rows, std::span<const PointSpec> expected)
        {
            for (const auto& wanted : expected)
            {
                const auto found = std::ranges::find_if(rows, [wanted](const Point& row)
                                                        { return parseSequence(row) == wanted.sequence; });
                if (found == rows.end())
                {
                    return false;
                }
            }
            return true;
        }

        std::map<std::size_t, const Point*> mapRowsBySequence(std::span<const Point> rows)
        {
            std::map<std::size_t, const Point*> mapped;
            for (std::size_t index = 0; index < rows.size(); ++index)
            {
                const auto& row = rows[index];
                const auto sequence = parseSequence(row);
                CAPTURE(index, findTag(row, "seq").value_or("<missing>"));
                REQUIRE(sequence.has_value());

                const auto result = mapped.emplace(*sequence, &row);
                CAPTURE(*sequence);
                REQUIRE(result.second);
            }
            return mapped;
        }

        std::vector<Point> waitForPoints(InfluxDB& http, std::string_view measurement, std::span<const PointSpec> expected)
        {
            std::vector<Point> points;
            auto observed = std::size_t{0};
            auto lastError = std::string{"no query result"};
            const auto ready = waitUntil(visibilityTimeout, pollInterval, [&]
                                         {
                try
                {
                    points = queryMeasurement(http, measurement);
                    observed = points.size();
                    return sequencesPresent(points, expected);
                }
                catch (const std::exception& error)
                {
                    lastError = error.what();
                    return false;
                } });

            if (!ready)
            {
                FAIL(std::format("Timed out waiting for '{}': expected {} point(s), observed {} (last error: {})",
                                 measurement,
                                 expected.size(),
                                 observed,
                                 lastError));
            }
            return points;
        }

        void verifyPoints(std::string_view measurement, std::span<const Point> rows, std::span<const PointSpec> specs)
        {
            REQUIRE(rows.size() == specs.size());

            const auto mapped = mapRowsBySequence(rows);
            for (const auto& spec : specs)
            {
                CAPTURE(spec.sequence, spec.payloadSize);
                const auto found = mapped.find(spec.sequence);
                REQUIRE(found != mapped.end());

                const Point& row = *found->second;
                const auto expectedFieldCount = spec.payloadSize > 0 ? std::size_t{2} : std::size_t{1};
                CAPTURE(row.getName(), row.getTags().size(), row.getFields().size());

                CHECK(row.getName() == measurement);
                CHECK(row.getTags().size() == 1);
                CHECK(row.getFields().size() == expectedFieldCount);
                CHECK(requireField<long long int>(row, "value") == static_cast<long long int>(spec.sequence));
                if (spec.payloadSize > 0)
                {
                    const std::string payload(spec.payloadSize, static_cast<char>('a' + (spec.sequence % 26)));
                    CHECK(requireField<std::string>(row, "payload") == payload);
                }
                else
                {
                    CHECK(findField(row, "payload") == nullptr);
                }
                CHECK(row.getTimestamp() == timestampFor(spec.sequence));
            }
        }

        void verifyDelivered(InfluxDB& http, std::string_view measurement, std::span<const PointSpec> specs)
        {
            verifyPoints(measurement, waitForPoints(http, measurement, specs), specs);
        }

        void writeIndividually(InfluxDB& db, const std::string& measurement, std::span<const PointSpec> specs)
        {
            for (const auto& spec : specs)
            {
                db.write(makePoint(measurement, spec));
            }
        }

        std::vector<PointSpec> buildSpecs(std::span<const std::size_t> pattern)
        {
            REQUIRE(!pattern.empty());

            std::vector<PointSpec> specs;
            std::size_t total = 0;
            while (total <= splitThreshold)
            {
                for (const auto size : pattern)
                {
                    const auto sequence = specs.size();
                    specs.push_back(PointSpec{sequence, size});
                    total += size;
                    if (total > splitThreshold)
                    {
                        return specs;
                    }
                }
            }
            return specs;
        }

        std::vector<PointSpec> splitSpecs()
        {
            constexpr std::array<std::size_t, 8> pattern{512, 1024, 768, 896, 640, 960, 1024, 704};
            return buildSpecs(pattern);
        }

        std::vector<PointSpec> variableSpecs()
        {
            constexpr std::array<std::size_t, 8> pattern{256, 1024, 512, 768, 896, 384, 640, 960};
            return buildSpecs(pattern);
        }
    }

    TEST_CASE_METHOD(UdpTestFixture, "UDP normal writes", "[UdpST]")
    {
        SECTION("Single point")
        {
            const auto name = uniqueName("single");
            const std::array specs{PointSpec{0, 0}};
            udp->write(makePoint(name, specs[0]));
            verifyDelivered(*http, name, specs);
        }

        SECTION("Multiple points")
        {
            const auto name = uniqueName("multiple");
            const std::array specs{PointSpec{0, 0}, PointSpec{1, 0}, PointSpec{2, 0}, PointSpec{3, 0}};
            udp->write(makePoints(name, specs));
            verifyDelivered(*http, name, specs);
        }
    }

    TEST_CASE_METHOD(UdpTestFixture, "UDP vector write split", "[UdpST]")
    {
        const auto specs = splitSpecs();
        requirePayloadWouldSplit(specs);

        const auto name = uniqueName("vector");
        udp->write(makePoints(name, specs));
        verifyDelivered(*http, name, specs);
    }

    TEST_CASE_METHOD(UdpTestFixture, "UDP automatic batch split", "[UdpST]")
    {
        const auto specs = splitSpecs();
        requirePayloadWouldSplit(specs);

        const auto name = uniqueName("auto_batch");
        udp->batchOf(specs.size());
        writeIndividually(*udp, name, specs);
        REQUIRE(udp->batchSize() == 0);
        verifyDelivered(*http, name, specs);
    }

    TEST_CASE_METHOD(UdpTestFixture, "UDP explicit batch flush split", "[UdpST]")
    {
        const auto specs = splitSpecs();
        requirePayloadWouldSplit(specs);

        const auto name = uniqueName("explicit_batch");
        udp->batchOf(specs.size() + 1);
        writeIndividually(*udp, name, specs);
        REQUIRE(udp->batchSize() == specs.size());
        udp->flushBatch();
        REQUIRE(udp->batchSize() == 0);
        verifyDelivered(*http, name, specs);
    }

    TEST_CASE_METHOD(UdpTestFixture, "UDP variable-length split", "[UdpST]")
    {
        const auto specs = variableSpecs();
        requirePayloadWouldSplit(specs);

        const auto name = uniqueName("variable");
        udp->write(makePoints(name, specs));
        verifyDelivered(*http, name, specs);
    }

    TEST_CASE_METHOD(UdpTestFixture, "UDP oversized point", "[UdpST]")
    {
        const auto name = uniqueName("oversized");
        REQUIRE_THROWS_AS(udp->write(makePoint(name, {0, 70'000})), InfluxDBException);

        const std::array expected{PointSpec{1, 0}};
        udp->write(makePoint(name, expected[0]));
        verifyPoints(name, waitForPoints(*http, name, expected), expected);

        // Absence cannot be proven; wait past the batch timeout to catch delayed or partial delivery.
        constexpr auto negativeSettlePeriod = 2s;
        std::this_thread::sleep_for(negativeSettlePeriod);
        verifyPoints(name, queryMeasurement(*http, name), expected);
    }
}
