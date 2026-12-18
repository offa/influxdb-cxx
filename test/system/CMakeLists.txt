add_executable(InfluxDBST InfluxDBST.cxx)
target_link_libraries(InfluxDBST PRIVATE InfluxDB Catch2::Catch2WithMain)

add_executable(HttpAuthST HttpAuthST.cxx)
target_link_libraries(HttpAuthST PRIVATE InfluxDB Catch2::Catch2WithMain)

add_executable(UdpST UdpST.cxx)
target_link_libraries(UdpST PRIVATE InfluxDB Catch2::Catch2WithMain Threads::Threads)

add_custom_target(systemtest
        COMMAND InfluxDBST
        COMMENT "Running system tests\n\n"
        VERBATIM
        )

add_custom_target(systemtest-auth
        COMMAND HttpAuthST
        COMMENT "Running system tests with authentication\n\n"
        VERBATIM
        )

add_custom_target(systemtest-udp
        COMMAND UdpST
        COMMENT "Running UDP system tests\n\n"
        VERBATIM
        )

