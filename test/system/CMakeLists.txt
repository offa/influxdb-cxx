add_library(SystemTestShared STATIC
    SystemTestEnvironment.cxx
    SystemTestServer.cxx
    V2Database.cxx
    )
target_link_libraries(SystemTestShared
    PUBLIC InfluxDB
    PRIVATE
        Catch2::Catch2
        cpr::cpr
        nlohmann_json::nlohmann_json
        Threads::Threads
    )

add_executable(InfluxDBST InfluxDBST.cxx)
target_link_libraries(InfluxDBST PRIVATE
    SystemTestShared
    Catch2::Catch2WithMain
    )

add_executable(HttpAuthST HttpAuthST.cxx)
target_link_libraries(HttpAuthST PRIVATE
    SystemTestShared
    Catch2::Catch2WithMain
    )

add_executable(UdpST UdpST.cxx)
target_link_libraries(UdpST PRIVATE
    SystemTestShared
    Catch2::Catch2WithMain
    Threads::Threads
    )

add_custom_target(systemtest
    COMMAND ${CMAKE_COMMAND} -E env
        INFLUXDBCXX_SYSTEMTEST_API=v1
        $<TARGET_FILE:InfluxDBST>
    COMMENT "Running system tests\n\n"
    VERBATIM
    )
add_dependencies(systemtest InfluxDBST)
add_custom_target(systemtest-v2
    COMMAND ${CMAKE_COMMAND} -E env
        INFLUXDBCXX_SYSTEMTEST_API=v2
        $<TARGET_FILE:InfluxDBST>
    COMMENT "Running InfluxDB 2.x system tests\n\n"
    VERBATIM
    )
add_dependencies(systemtest-v2 InfluxDBST)
add_custom_target(systemtest-auth
    COMMAND ${CMAKE_COMMAND} -E env
        INFLUXDBCXX_SYSTEMTEST_API=v1
        INFLUXDBCXX_SYSTEMTEST_AUTH=basic
        $<TARGET_FILE:InfluxDBST>
    COMMAND $<TARGET_FILE:HttpAuthST>
    COMMENT "Running system tests with authentication\n\n"
    VERBATIM
    )
add_dependencies(systemtest-auth InfluxDBST HttpAuthST)
add_custom_target(systemtest-udp
    COMMAND $<TARGET_FILE:UdpST>
    COMMENT "Running UDP system tests\n\n"
    VERBATIM
    )
add_dependencies(systemtest-udp UdpST)
