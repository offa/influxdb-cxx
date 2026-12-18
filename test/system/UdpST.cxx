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
#include "InfluxDB/InfluxDBFactory.h"
#include "InfluxDB/Point.h"
#include "InfluxDB/TimePrecision.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <charconv>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <format>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

namespace influxdb::test
{
    namespace
    {
        using namespace std::chrono_literals;

        constexpr std::size_t maxDatagramSize = 65507;
        constexpr std::size_t portableMaxPayloadSize = 1024;
        constexpr auto visibilityTimeout = 15s;
        constexpr auto readinessTimeout = 30s;
        constexpr std::int64_t timestampBase = 1'700'000'000'000'000'000;

        struct Config
        {
            std::uint16_t udpPort;
            std::string database;
        };

        struct ExpectedPoint
        {
            std::size_t sequence;
            std::size_t payloadSize;
            std::chrono::sys_time<std::chrono::nanoseconds> timestamp;
        };

        Config loadConfig()
        {
            return Config{
                .udpPort = parsePort(getEnvOrDefault("INFLUXDBCXX_SYSTEMTEST_UDP_PORT", "8089"), "INFLUXDBCXX_SYSTEMTEST_UDP_PORT"),
                .database = getEnvOrDefault("INFLUXDBCXX_SYSTEMTEST_UDP_DATABASE", "st_udp")};
        }

        const Config& testConfig()
        {
            static const Config config = loadConfig();
            return config;
        }

        std::unique_ptr<InfluxDB> makeUdpClient(const Config& config)
        {
            auto db = InfluxDBFactory::Get(std::format("udp://{}:{}", systemTestConfig().host, config.udpPort));
            db->setTimePrecision(TimePrecision::NanoSeconds);
            return db;
        }

        std::string makeRunId()
        {
            std::random_device randomDevice;
            const std::uint64_t clockValue = std::chrono::steady_clock::now().time_since_epoch().count();
            const auto seed = clockValue ^ (static_cast<std::uint64_t>(randomDevice()) << 32) ^ static_cast<std::uint64_t>(randomDevice());
            std::mt19937_64 generator{seed};
            return std::format("{:016x}", generator());
        }

        const std::string& runId()
        {
            static const auto id = makeRunId();
            return id;
        }

        std::string makeMeasurement(std::string_view label)
        {
            return std::format("udp_st_{}_{}", label, runId());
        }

        std::chrono::sys_time<std::chrono::nanoseconds> timestampFor(std::size_t sequence)
        {
            return std::chrono::sys_time<std::chrono::nanoseconds>{std::chrono::nanoseconds{timestampBase + static_cast<std::int64_t>(sequence)}};
        }

        std::string makePayload(std::size_t sequence, std::size_t size)
        {
            return std::string(size, static_cast<char>('a' + (sequence % 26)));
        }

        Point makePoint(const std::string& measurement, std::size_t sequence, std::size_t payloadSize)
        {
            Point point{measurement};
            point.addTag("seq", std::to_string(sequence));
            point.addField("value", static_cast<long long int>(sequence));
            if (payloadSize > 0)
            {
                point.addField("payload", makePayload(sequence, payloadSize));
            }
            point.setTimestamp(timestampFor(sequence));
            return point;
        }

        std::vector<Point> makePoints(const std::string& measurement, std::span<const std::size_t> payloadSizes)
        {
            std::vector<Point> points;
            points.reserve(payloadSizes.size());
            for (std::size_t i = 0; i < payloadSizes.size(); ++i)
            {
                points.push_back(makePoint(measurement, i, payloadSizes[i]));
            }
            return points;
        }

        std::vector<ExpectedPoint> expectedPoints(std::span<const std::size_t> payloadSizes)
        {
            std::vector<ExpectedPoint> expected;
            expected.reserve(payloadSizes.size());
            for (std::size_t i = 0; i < payloadSizes.size(); ++i)
            {
                expected.push_back(ExpectedPoint{i, payloadSizes[i], timestampFor(i)});
            }
            return expected;
        }

        std::vector<ExpectedPoint> expectedPoint(std::size_t sequence, std::size_t payloadSize)
        {
            return {ExpectedPoint{sequence, payloadSize, timestampFor(sequence)}};
        }

        void requirePayloadWouldSplit(std::span<const std::size_t> payloadSizes)
        {
            // Raw payload bytes are a conservative lower bound: the serialized line protocol is larger,
            // so exceeding the datagram limit here guarantees that the write must be split.
            const auto total = std::accumulate(payloadSizes.begin(), payloadSizes.end(), std::size_t{0});
            REQUIRE(total > maxDatagramSize + 1024);
            REQUIRE(std::ranges::all_of(payloadSizes, [](std::size_t size)
                                        { return size > 0 && size <= portableMaxPayloadSize; }));
        }

        template <std::predicate Operation, std::invocable<const std::exception&> ErrorHandler>
        bool pollUntil(std::chrono::steady_clock::duration timeout, std::chrono::milliseconds interval, Operation operation, ErrorHandler onError)
        {
            const auto deadline = std::chrono::steady_clock::now() + timeout;

            while (std::chrono::steady_clock::now() < deadline)
            {
                try
                {
                    if (operation())
                    {
                        return true;
                    }
                }
                catch (const std::exception& error)
                {
                    onError(error);
                }

                const auto next = std::chrono::steady_clock::now() + interval;
                std::this_thread::sleep_until(std::min(next, deadline));
            }

            return false;
        }

        bool isAuthenticationError(std::string_view message)
        {
            return message.find("(401)") != std::string_view::npos || message.find("(403)") != std::string_view::npos;
        }

        void waitForHttp(InfluxDB& http)
        {
            auto lastError = std::string{"no query response"};

            const auto ready = pollUntil(
                readinessTimeout,
                100ms,
                [&http]
                { return !http.execute("SHOW DATABASES").empty(); },
                [&lastError](const std::exception& error)
                {
                    const std::string message = error.what();
                    if (isAuthenticationError(message))
                    {
                        throw std::runtime_error{
                            std::format("InfluxDB HTTP endpoint rejected authentication: {}", message)};
                    }
                    lastError = message;
                });

            if (!ready)
            {
                throw std::runtime_error{std::format("InfluxDB HTTP endpoint did not become ready: {}", lastError)};
            }
        }

        std::runtime_error databaseSetupError(const Config& config, const std::string& detail)
        {
            return std::runtime_error{std::format("InfluxDB HTTP setup failed: The UDP system test requires an authentication-disabled instance with a writable database '{}' (or permission to create it): {}", config.database, detail)};
        }

        void requireDatabase(InfluxDB& http, const Config& config)
        {
            const auto expected = std::format(R"(["{}"])", config.database);
            auto lastError = std::string{"database is not present"};

            const auto ready = pollUntil(
                readinessTimeout,
                100ms,
                [&http, &expected]
                { return http.execute("SHOW DATABASES").find(expected) != std::string::npos; },
                [&config, &lastError](const std::exception& error)
                {
                    const std::string message = error.what();
                    if (isAuthenticationError(message))
                    {
                        throw databaseSetupError(config, message);
                    }
                    lastError = message;
                });

            if (!ready)
            {
                throw databaseSetupError(config, lastError);
            }
        }

        void waitForUdp(const Config& config, InfluxDB& http)
        {
            auto udp = makeUdpClient(config);
            const auto probeMeasurement = makeMeasurement("probe");
            auto lastError = std::string{"probe not visible yet"};
            std::size_t attempt = 0;

            const auto ready = pollUntil(
                readinessTimeout,
                200ms,
                [&]() -> bool
                {
                    udp->write(makePoint(probeMeasurement, attempt++, 0));
                    return !http.query(std::format(R"(SELECT * FROM "{}")", probeMeasurement)).empty();
                },
                [&lastError](const std::exception& error)
                { lastError = error.what(); });

            if (!ready)
            {
                throw std::runtime_error{std::format("InfluxDB UDP endpoint did not become ready: {} (ensure the UDP listener writes to database '{}' with nanosecond precision)", lastError, config.database)};
            }
        }

        void ensureEnvironment()
        {
            static const auto failure = []() -> std::string
            {
                try
                {
                    const auto& config = testConfig();
                    auto http = makeClient(config.database);
                    waitForHttp(*http);
                    try
                    {
                        http->createDatabaseIfNotExists();
                    }
                    catch (const std::exception& error)
                    {
                        throw databaseSetupError(config, std::format("database could not be created: {}", error.what()));
                    }
                    requireDatabase(*http, config);
                    waitForUdp(config, *http);
                    return {};
                }
                catch (const std::exception& error)
                {
                    return error.what();
                }
            }();

            if (!failure.empty())
            {
                throw std::runtime_error{std::format("UDP system test environment is not ready: {}", failure)};
            }
        }

        struct TestContext
        {
            std::unique_ptr<InfluxDB> http;
            std::unique_ptr<InfluxDB> udp;
        };

        TestContext makeTestContext()
        {
            ensureEnvironment();
            const auto& config = testConfig();
            return TestContext{makeClient(config.database), makeUdpClient(config)};
        }

        std::vector<Point> queryMeasurement(InfluxDB& http, std::string_view measurement)
        {
            return http.query(std::format(R"(SELECT * FROM "{}" GROUP BY *)", measurement));
        }

        std::vector<Point> waitForPoints(InfluxDB& http, std::string_view measurement, std::size_t expectedCount)
        {
            auto observed = std::size_t{0};
            auto lastError = std::string{"no query result"};
            std::vector<Point> points;

            const auto ready = pollUntil(
                visibilityTimeout,
                100ms,
                [&]() -> bool
                {
                    points = queryMeasurement(http, measurement);
                    observed = points.size();
                    return points.size() >= expectedCount;
                },
                [&lastError](const std::exception& error)
                { lastError = error.what(); });

            if (!ready)
            {
                throw std::runtime_error{std::format("Timed out waiting for '{}': expected {} point(s), observed {} ({})", measurement, expectedCount, observed, lastError)};
            }

            return points;
        }

        std::optional<std::string> tagField(const Point& point, std::string_view name)
        {
            const auto& tags = point.getTagSet();
            const auto found = std::ranges::find_if(
                tags,
                [name](const auto& tag)
                { return tag.first == name; });
            if (found == tags.end())
            {
                return {};
            }
            return found->second;
        }

        const Point::FieldValue* findField(const Point& point, std::string_view name)
        {
            const auto& fields = point.getFieldSet();
            const auto found = std::ranges::find_if(
                fields,
                [name](const auto& field)
                { return field.first == name; });
            if (found == fields.end())
            {
                return nullptr;
            }
            return &found->second;
        }

        std::string fieldTypeName(const Point& point, std::string_view name)
        {
            const auto* value = findField(point, name);
            if (value == nullptr)
            {
                return "missing";
            }
            return std::format("variant index {}", value->index());
        }

        std::optional<std::string> stringField(const Point& point, std::string_view name)
        {
            const auto* value = findField(point, name);
            if (value == nullptr)
            {
                return {};
            }
            if (const auto* text = std::get_if<std::string>(value); text != nullptr)
            {
                return *text;
            }
            return {};
        }

        std::optional<long long int> integerField(const Point& point, std::string_view name)
        {
            const auto* value = findField(point, name);
            if (value == nullptr)
            {
                return {};
            }
            return std::visit(
                [](auto number) -> std::optional<long long int>
                {
                    using Number = decltype(number);
                    if constexpr (std::integral<Number> && !std::same_as<Number, bool>)
                    {
                        return static_cast<long long int>(number);
                    }
                    return {};
                },
                *value);
        }

        void verifyPoints(std::string_view measurement, std::span<const Point> rows, std::span<const ExpectedPoint> expected)
        {
            REQUIRE(rows.size() == expected.size());

            std::map<std::size_t, const Point*> rowsBySequence;
            for (const auto& row : rows)
            {
                REQUIRE(row.getTagSet().size() == 1);
                CAPTURE(row.getNameView(), measurement);
                CHECK(row.getNameView() == measurement);

                const auto sequenceText = tagField(row, "seq");
                REQUIRE(sequenceText.has_value());

                std::size_t sequence = 0;
                const auto* const begin = sequenceText->data();
                const auto* const end = begin + sequenceText->size();
                const auto [ptr, ec] = std::from_chars(begin, end, sequence);
                REQUIRE(ec == std::errc{});
                REQUIRE(ptr == end);

                const auto inserted = rowsBySequence.emplace(sequence, &row);
                CAPTURE(sequence);
                REQUIRE(inserted.second);
            }

            for (const auto& wanted : expected)
            {
                CAPTURE(wanted.sequence, wanted.payloadSize);
                const auto found = rowsBySequence.find(wanted.sequence);
                REQUIRE(found != rowsBySequence.end());
                const auto& row = *found->second;

                const auto expectedFieldCount = wanted.payloadSize > 0 ? std::size_t{2} : std::size_t{1};
                CAPTURE(row.getFieldSet().size(), expectedFieldCount);
                CHECK(row.getFieldSet().size() == expectedFieldCount);

                CAPTURE(fieldTypeName(row, "value"));
                const auto value = integerField(row, "value");
                REQUIRE(value.has_value());
                CHECK(*value == static_cast<long long int>(wanted.sequence));

                if (wanted.payloadSize > 0)
                {
                    CAPTURE(fieldTypeName(row, "payload"));
                    const auto payload = stringField(row, "payload");
                    REQUIRE(payload.has_value());
                    const auto payloadMatches = *payload == makePayload(wanted.sequence, wanted.payloadSize);
                    CHECK(payloadMatches);
                }
                else
                {
                    CHECK(findField(row, "payload") == nullptr);
                }

                const auto actualTimestamp = row.getTimestamp().time_since_epoch().count();
                const auto expectedTimestamp = wanted.timestamp.time_since_epoch().count();
                CAPTURE(actualTimestamp, expectedTimestamp);
                CHECK(actualTimestamp == expectedTimestamp);
            }
        }

        std::vector<std::size_t> buildPayloadSizes(std::span<const std::size_t> pattern)
        {
            REQUIRE(!pattern.empty());

            constexpr auto target = maxDatagramSize + 1024;
            std::vector<std::size_t> sizes;
            std::size_t total = 0;

            while (total <= target)
            {
                for (const auto size : pattern)
                {
                    sizes.push_back(size);
                    total += size;
                    if (total > target)
                    {
                        return sizes;
                    }
                }
            }

            return sizes;
        }

        std::vector<std::size_t> splitPayloadSizes()
        {
            constexpr std::array<std::size_t, 8> pattern{512, 1024, 768, 896, 640, 960, 1024, 704};
            return buildPayloadSizes(pattern);
        }

        std::vector<std::size_t> variablePayloadSizes()
        {
            constexpr std::array<std::size_t, 8> pattern{256, 1024, 512, 768, 896, 384, 640, 960};
            return buildPayloadSizes(pattern);
        }
    }

    TEST_CASE("UDP normal writes", "[UdpST]")
    {
        auto context = makeTestContext();

        SECTION("Single point")
        {
            const auto measurement = makeMeasurement("single");
            context.udp->write(makePoint(measurement, 0, 0));

            verifyPoints(measurement,
                         waitForPoints(*context.http, measurement, 1),
                         expectedPoint(0, 0));
        }

        SECTION("Multiple points")
        {
            const auto measurement = makeMeasurement("multiple");
            const std::vector<std::size_t> payloadSizes{0, 0, 0, 0};
            context.udp->write(makePoints(measurement, payloadSizes));

            verifyPoints(measurement,
                         waitForPoints(*context.http, measurement, payloadSizes.size()),
                         expectedPoints(payloadSizes));
        }
    }

    TEST_CASE("UDP vector write split", "[UdpST]")
    {
        auto context = makeTestContext();
        const auto measurement = makeMeasurement("vector");
        const auto payloadSizes = splitPayloadSizes();
        requirePayloadWouldSplit(payloadSizes);

        context.udp->write(makePoints(measurement, payloadSizes));

        verifyPoints(measurement,
                     waitForPoints(*context.http, measurement, payloadSizes.size()),
                     expectedPoints(payloadSizes));
    }

    TEST_CASE("UDP automatic batch split", "[UdpST]")
    {
        auto context = makeTestContext();
        const auto measurement = makeMeasurement("auto_batch");
        const auto payloadSizes = splitPayloadSizes();
        requirePayloadWouldSplit(payloadSizes);

        context.udp->batchOf(payloadSizes.size());
        for (std::size_t i = 0; i < payloadSizes.size(); ++i)
        {
            context.udp->write(makePoint(measurement, i, payloadSizes[i]));
        }
        REQUIRE(context.udp->batchSize() == 0);

        verifyPoints(measurement,
                     waitForPoints(*context.http, measurement, payloadSizes.size()),
                     expectedPoints(payloadSizes));
    }

    TEST_CASE("UDP explicit batch flush split", "[UdpST]")
    {
        auto context = makeTestContext();
        const auto measurement = makeMeasurement("explicit_batch");
        const auto payloadSizes = splitPayloadSizes();
        requirePayloadWouldSplit(payloadSizes);

        context.udp->batchOf(payloadSizes.size() + 1);
        for (std::size_t i = 0; i < payloadSizes.size(); ++i)
        {
            context.udp->write(makePoint(measurement, i, payloadSizes[i]));
        }
        REQUIRE(context.udp->batchSize() == payloadSizes.size());
        context.udp->flushBatch();
        REQUIRE(context.udp->batchSize() == 0);

        verifyPoints(measurement,
                     waitForPoints(*context.http, measurement, payloadSizes.size()),
                     expectedPoints(payloadSizes));
    }

    TEST_CASE("UDP variable-length split", "[UdpST]")
    {
        auto context = makeTestContext();
        const auto measurement = makeMeasurement("variable");
        const auto payloadSizes = variablePayloadSizes();
        requirePayloadWouldSplit(payloadSizes);

        context.udp->write(makePoints(measurement, payloadSizes));

        verifyPoints(measurement,
                     waitForPoints(*context.http, measurement, payloadSizes.size()),
                     expectedPoints(payloadSizes));
    }

    TEST_CASE("UDP oversized point", "[UdpST]")
    {
        auto context = makeTestContext();
        const auto measurement = makeMeasurement("oversized");

        REQUIRE_THROWS_AS(context.udp->write(makePoint(measurement, 0, 70'000)),
                          InfluxDBException);

        context.udp->write(makePoint(measurement, 1, 0));
        verifyPoints(measurement, waitForPoints(*context.http, measurement, 1), expectedPoint(1, 0));

        // Absence cannot be proven; wait past the batch timeout to catch delayed or partial delivery.
        // Exceeds InfluxDB's default 1s UDP batch timeout so delayed data would become visible.
        constexpr auto negativeSettlePeriod = 2s;
        std::this_thread::sleep_for(negativeSettlePeriod);
        verifyPoints(measurement, queryMeasurement(*context.http, measurement), expectedPoint(1, 0));
    }
}
