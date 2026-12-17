include(Coverage)

find_package(Catch2 REQUIRED)
find_package(trompeloeil REQUIRED)

if (NOT TARGET trompeloeil::trompeloeil)
    message(FATAL_ERROR "trompeloeil was found but does not provide the imported target trompeloeil::trompeloeil")
endif()

if (MSVC)
    target_compile_definitions(trompeloeil::trompeloeil INTERFACE NOMINMAX)
endif()

add_subdirectory("mock")


function(add_unittest name)
    set(multiValueArgs DEPENDS)
    cmake_parse_arguments(TEST_OPTION "" "" ${multiValueArgs} ${ARGN})

    add_executable(${name} ${name}.cxx)
    target_link_libraries(${name} PRIVATE
        ${TEST_OPTION_DEPENDS}
        Catch2::Catch2WithMain
        trompeloeil::trompeloeil
        Threads::Threads
        )
    target_include_directories(${name}
        PRIVATE
            ${PROJECT_SOURCE_DIR}/src
            ${CMAKE_CURRENT_SOURCE_DIR}/mock
            )
    add_test(NAME ${name} COMMAND ${name})
endfunction()

add_unittest(PointTest DEPENDS InfluxDB)
add_unittest(LineProtocolTest DEPENDS InfluxDB InfluxDB-Internal)
add_unittest(InfluxDBTest DEPENDS InfluxDB)
add_unittest(DatagramSplitTest DEPENDS InfluxDB)
add_unittest(InfluxDBFactoryTest DEPENDS InfluxDB)
add_unittest(ProxyTest DEPENDS InfluxDB)
add_unittest(HttpTest DEPENDS InfluxDB-Core InfluxDB-Internal InfluxDB-Transports CprMock Threads::Threads)
add_unittest(UriParserTest DEPENDS InfluxDB)
add_unittest(QueryParserTest DEPENDS InfluxDB InfluxDB-Internal)

if (NOT WIN32)
    add_unittest(SocketTransportTest DEPENDS InfluxDB InfluxDB-Transports)
endif()


set(unittest_commands
    COMMAND PointTest
    COMMAND LineProtocolTest
    COMMAND InfluxDBTest
    COMMAND DatagramSplitTest
    COMMAND InfluxDBFactoryTest
    COMMAND ProxyTest
    COMMAND HttpTest
    COMMAND UriParserTest
    COMMAND QueryParserTest
    )

if (NOT WIN32)
    list(APPEND unittest_commands COMMAND SocketTransportTest)
endif()

add_custom_target(unittest ${unittest_commands}
    COMMENT "Running unit tests\n\n"
    VERBATIM
    )


if (INFLUXCXX_SYSTEMTEST)
    add_subdirectory(system)
endif()
