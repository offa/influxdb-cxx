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

#include "InfluxDB/InfluxDBException.h"

#include <array>
#include <charconv>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <limits>
#include <string>
#include <system_error>

namespace influxdb::internal
{
    template <std::floating_point T>
    void validateFloatingPoint(T value)
    {
        if (!std::isfinite(value))
        {
            throw InfluxDBException{"Floating-point field value must be finite"};
        }
    }

    template <std::floating_point T>
    void appendFloatingPointUnchecked(std::string& output, T value)
    {
        constexpr std::size_t bufferSize{std::numeric_limits<T>::max_digits10 + 16};
        std::array<char, bufferSize> buffer;
        const auto [ptr, ec] = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
        if (ec != std::errc{})
        {
            throw InfluxDBException{"Failed to format floating-point field value"};
        }

        output.append(buffer.data(), static_cast<std::size_t>(ptr - buffer.data()));
    }

    template <std::floating_point T>
    void appendFloatingPoint(std::string& output, T value)
    {
        validateFloatingPoint(value);
        appendFloatingPointUnchecked(output, value);
    }

    template <std::integral T>
    void appendInteger(std::string& output, T value, char suffix = '\0')
    {
        constexpr std::size_t bufferSize{static_cast<std::size_t>(std::numeric_limits<T>::digits10) + 4};
        std::array<char, bufferSize> buffer;
        const auto [ptr, ec] = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
        if (ec != std::errc{})
        {
            throw InfluxDBException{"Failed to format integer value"};
        }

        output.append(buffer.data(), static_cast<std::size_t>(ptr - buffer.data()));
        if (suffix != '\0')
        {
            output.push_back(suffix);
        }
    }
}
