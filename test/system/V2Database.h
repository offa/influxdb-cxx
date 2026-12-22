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

#include <string>
#include <vector>

namespace influxdb::test
{
    class V2Database
    {
    public:
        V2Database(std::string baseUrl, std::string token, std::string org, std::string name);
        ~V2Database() noexcept;

        V2Database(const V2Database&) = delete;
        V2Database& operator=(const V2Database&) = delete;
        V2Database(V2Database&&) = delete;
        V2Database& operator=(V2Database&&) = delete;

        void create();
        void remove();

    private:
        [[nodiscard]] std::string resolveOrgId();
        void createBucket();
        void createMapping();
        [[nodiscard]] std::vector<std::string> mappingIds() const;
        void removeMappings();
        void removeBucket();

        std::string mBaseUrl;
        std::string mToken;
        std::string mOrg;
        std::string mName;
        std::string mOrgId;
        std::string mBucketId;
        bool mRemoved{false};
    };
}
