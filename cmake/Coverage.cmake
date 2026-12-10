if(INFLUXCXX_COVERAGE)
  if(MSVC OR CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC"
          OR NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    message(FATAL_ERROR "Coverage requires GCC or Clang")
  endif()
  add_compile_options(--coverage)
  add_link_options(--coverage)
endif()
