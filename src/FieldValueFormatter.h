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

#include "InfluxDB/Point.h"
#include "NumberFormat.h"
#include "Overloaded.h"
#include <concepts>
#include <string>
#include <variant>

namespace influxdb::internal
{
    template <class Policy>
    void formatFieldValue(std::string& output, const Point::FieldValue& value, const Policy& policy)
    {
        std::visit(overloaded{
                       [&output](std::signed_integral auto v)
                       { appendInteger(output, v, 'i'); },
                       [&output](std::unsigned_integral auto v)
                       { appendInteger(output, v, 'u'); },
                       [&output, &policy](std::floating_point auto v)
                       { policy.appendFloatingPoint(output, v); },
                       [&output, &policy](const std::string& v)
                       { policy.appendString(output, v); },
                       [&output](bool v)
                       { output.append(v ? "true" : "false"); },
                   },
                   value);
    }
}
