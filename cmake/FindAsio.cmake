# Locate standalone Asio and provide the asio::asio interface target.

find_path(Asio_INCLUDE_DIR
    NAMES asio.hpp
    DOC "Directory containing asio.hpp"
)

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(Asio
    REQUIRED_VARS Asio_INCLUDE_DIR
    FAIL_MESSAGE "Standalone Asio not found. Install Asio or use Conan."
)

if(Asio_FOUND AND NOT TARGET asio::asio)
    add_library(asio::asio INTERFACE IMPORTED)
    set_target_properties(asio::asio PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES "${Asio_INCLUDE_DIR}"
    )
    target_compile_definitions(asio::asio INTERFACE ASIO_STANDALONE)
    if(WIN32)
        target_link_libraries(asio::asio INTERFACE ws2_32 mswsock)
    endif()
endif()

mark_as_advanced(Asio_INCLUDE_DIR)
