# influxdb-cxx

[![ci](https://github.com/offa/influxdb-cxx/actions/workflows/ci.yml/badge.svg)](https://github.com/offa/influxdb-cxx/actions/workflows/ci.yml)
[![GitHub release](https://img.shields.io/github/release/offa/influxdb-cxx.svg)](https://github.com/offa/influxdb-cxx/releases)
[![License](https://img.shields.io/badge/license-MIT-yellow.svg)](LICENSE)
![C++](https://img.shields.io/badge/c++-20-green.svg)
[![Conan Center](https://img.shields.io/conan/v/influxdb-cxx)](https://conan.io/center/recipes/influxdb-cxx)

InfluxDB C++ client library
 - Batch write
 - Data exploration
 - Supported transports
   - HTTP/HTTPS
   - UDP
   - Unix datagram socket
   - TCP

*Fork of the unmaintained [awegrzyn/influxdb-cxx](https://github.com/awegrzyn/influxdb-cxx) project.*

## Installation

### Build requirements
 - CMake 3.16+
 - C++20 compiler

### Dependencies
 - [**cpr**](https://github.com/libcpr/cpr)<sup>i)</sup>
 - [**nlohmann json**](https://github.com/nlohmann/json)
 - [**Asio**](https://think-async.com/Asio/) *(Build only)*

 <sup>i)</sup> *cpr* needs to provide [CMake support](https://github.com/libcpr/cpr#find_package); some systems need to call `ldconfig` after *.so* installation.


### Generic
 ```bash
mkdir build && cd build
cmake ..
sudo make install
 ```

## Quick start

### Include in CMake project

The InfluxDB library is exported as target `InfluxData::InfluxDB`.

```cmake
project(example)

find_package(InfluxDB)

add_executable(example-influx main.cpp)
target_link_libraries(example-influx PRIVATE InfluxData::InfluxDB)
```

This target is also provided when the project is included as a subdirectory.

```cmake
project(example)
add_subdirectory(influxdb-cxx)
add_executable(example-influx main.cpp)
target_link_libraries(example-influx PRIVATE InfluxData::InfluxDB)
```

Alternatively, use CMake's `FetchContent` to download and include the library at configure time.

```cmake
include(FetchContent)

FetchContent_Declare(
  influxdb-cxx
  GIT_REPOSITORY https://github.com/offa/influxdb-cxx.git
  GIT_TAG <release-tag-or-commit> # e.g. v0.8.1
)
FetchContent_MakeAvailable(influxdb-cxx)

add_executable(example-influx main.cpp)
target_link_libraries(example-influx PRIVATE InfluxData::InfluxDB)
```

The library's dependencies must still be discoverable by CMake, for example via `find_package`, Conan, or their own `FetchContent` declarations. Tests are disabled automatically when the library is included as a subproject.

### Basic write

```cpp
// Provide complete URI
auto influxdb = influxdb::InfluxDBFactory::Get("http://localhost:8086?db=test");
influxdb->write(influxdb::Point{"test"}
  .addField("value", 10)
  .addTag("host", "localhost")
);
```

### Batch write

```cpp
auto influxdb = influxdb::InfluxDBFactory::Get("http://localhost:8086?db=test");
// Write batches of 100 points
influxdb->batchOf(100);

for (;;) {
  influxdb->write(influxdb::Point{"test"}.addField("value", 10));
}
```

###### Note:

The batch size counts points, not encoded bytes. Choose it according to your point sizes and the limits of your transport and InfluxDB deployment.

When batch write is enabled, call `flushBatch()` to flush pending batches.
Batches are not flushed automatically, so this is required to ensure all points are written.

```cpp
auto influxdb = influxdb::InfluxDBFactory::Get("http://localhost:8086?db=test");
influxdb->batchOf(3);
influxdb->write(influxdb::Point{"test"}.addField("value", 1));
influxdb->write(influxdb::Point{"test"}.addField("value", 2));

// Flush batches, both points are written
influxdb->flushBatch();
```


### Query

```cpp
// Available over HTTP only
auto influxdb = influxdb::InfluxDBFactory::Get("http://localhost:8086?db=test");
// Pass an InfluxQL query to get list of points
std::vector<influxdb::Point> points = influxdb->query("SELECT * FROM test");
```

### Execute cmd

```cpp
auto influxdb = influxdb::InfluxDBFactory::Get("http://localhost:8086?db=test");

// Execute a command and receive its response
const auto response = influxdb->execute("SHOW DATABASES");
```

## Transports

Supported transports:

| Name        | URI protocol   | Sample URI                            |
| ----------- |:--------------:| -------------------------------------:|
| HTTP        | `http`/`https` | `http://localhost:8086?db=<db>`       |
| TCP         | `tcp`          | `tcp://localhost:8094`                |
| UDP         | `udp`          | `udp://localhost:8094`                |
| Unix socket | `unix`         | `unix:///tmp/telegraf.sock`           |

Unix socket availability is platform-dependent; Unix sockets are not supported on Windows.

For datagram transports (UDP and Unix sockets), writes that exceed the transport's datagram size limit are automatically split into multiple datagrams at point boundaries.

## API Overview

The InfluxDB C++ client provides the following public methods. Availability depends on the underlying transport.

| Method                          | HTTP/HTTPS | TCP | UDP | Unix socket |
|---------------------------------|:----------:|:---:|:---:|:-----------:|
| Write                           | ✅         | ✅  | ✅  | ✅          |
| Batched Write                   | ✅         | ✅  | ✅  | ✅          |
| Global Tags                     | ✅         | ✅  | ✅  | ✅          |
| Query                           | ✅         | ❌  | ❌  | ❌          |
| Execute command                 | ✅         | ❌  | ❌  | ❌          |
| Create Database                 | ✅         | ❌  | ❌  | ❌          |
| Ping                            | ✅         | ❌  | ❌  | ❌          |
| Timestamp precision             | ✅         | ✅* | ✅* | ✅*         |
| Proxy                           | ✅         | ❌  | ❌  | ❌          |

\* Client-side formatting only; configure the receiver to use the same precision.

**Note:** Methods marked with ❌ are not supported and throw `InfluxDBException` when used.

### Builder API

For advanced HTTP configuration, use the builder pattern:

```cpp
auto influxdb = influxdb::InfluxDBBuilder::http("http://localhost:8086?db=test")
    .setTimeout(std::chrono::milliseconds{20})
    .setAuthToken("<token>")
    .setBasicAuthentication("user", "pass")
    .setProxy(proxy)
    .setVerifyCertificate(true)
    .connect();
```

A successful `connect()` consumes the builder. Configure all options before connecting; reusing a consumed builder throws `InfluxDBException`.

### Configuration by URI

An underlying transport is configurable by passing an URI. `[protocol]` determines the actual transport type:

```cpp
auto influxdb = influxdb::InfluxDBFactory::Get("http://localhost:8086?db=test");
```

URI format depends on the transport:

#### HTTP/HTTPS

The database is required and must be given as a query parameter:

```
[protocol]://[username:password@]host:port?db=<database>

# Auth token:
[protocol]://[token@]host:port?db=<database>
```

The database name may be percent-encoded; a `%` that is not followed by two hexadecimal digits is kept literally. Only the `db` query parameter is parsed; all other query parameters are ignored. Malformed query syntax, such as an empty parameter name (`?=value`) or `db` without a value, is rejected.

#### TCP, UDP, Unix socket

No database parameter is used:

```
tcp://host:port
udp://host:port
unix:///path/to/socket
```


## InfluxDB v2.x compatibility

The support for InfluxDB v2.x is limited at the moment. However, it is possible to use the v1.x compatibility backend.

Please visit [*InfluxDB 1.x compatibility API* docs](https://docs.influxdata.com/influxdb/v2.6/reference/api/influxdb-1x/) for more information.

To create a v1.x compatible user (as described [here](https://docs.influxdata.com/influxdb/v2.6/reference/cli/influx/v1/auth/)):

```sh
influx v1 auth create --read-bucket ${BUCKET_ID} --write-bucket ${BUCKET_ID} --username ${USERNAME} --password ${PASSWORD}
```


## Thread safety

This library is not thread-safe. Using it in a multi-threaded environment without proper synchronization mechanisms may lead to unexpected behavior and data corruption.
