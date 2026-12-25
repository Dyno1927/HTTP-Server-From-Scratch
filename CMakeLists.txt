cmake_minimum_required(VERSION 3.20)

project(http_server
    VERSION 0.1.0
    DESCRIPTION "Small HTTP/1.1 server library (from scratch)"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(GNUInstallDirs)
find_package(Threads REQUIRED)

# --- Library ---------------------------------------------------------------
# TODO(phase-9): move public headers to Include/http/ (Server.hpp, Request.hpp,
# Response.hpp, Router.hpp, etc.). Keep internal headers private (Src/ or
# Src/Internal/). For now this lists the current sources as a starting point.
set(HTTP_SERVER_SOURCES
    Src/HTTPParser.cpp
    Src/HTTPResponse.cpp
    Src/Router.cpp
    Src/StaticFileHandler.cpp
    Src/Server.cpp
)

add_library(http_server ${HTTP_SERVER_SOURCES})
add_library(http_server::http_server ALIAS http_server)

target_include_directories(http_server
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/Src
)

target_compile_features(http_server PUBLIC cxx_std_20)
target_link_libraries(http_server PUBLIC Threads::Threads)

if (CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(http_server PRIVATE -Wall -Wextra -Wpedantic)
endif()

# --- Example app -----------------------------------------------------------
# TODO(phase-9): move demo wiring (routes/store) out of the library into this
# example. The example should use only public headers.
option(HTTP_SERVER_BUILD_EXAMPLES "Build example applications" ON)
if (HTTP_SERVER_BUILD_EXAMPLES)
    add_executable(basic_server Examples/BasicServer.cpp)
    target_link_libraries(basic_server PRIVATE http_server::http_server)
endif()

# --- Tests -----------------------------------------------------------------
# TODO(phase-9): port existing Makefile tests into CTest.
option(HTTP_SERVER_BUILD_TESTS "Build tests" ON)
if (HTTP_SERVER_BUILD_TESTS)
    enable_testing()

    add_executable(parser_tests Tests/ParserTests.cpp Src/HTTPParser.cpp)
    target_include_directories(parser_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Include)
    target_compile_features(parser_tests PRIVATE cxx_std_20)
    add_test(NAME parser_tests COMMAND parser_tests)

    add_executable(response_tests Tests/ResponseTests.cpp Src/HTTPResponse.cpp)
    target_include_directories(response_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Include)
    target_compile_features(response_tests PRIVATE cxx_std_20)
    add_test(NAME response_tests COMMAND response_tests)

    add_executable(router_tests
        Tests/RouterTests.cpp
        Src/Router.cpp
        Src/HTTPResponse.cpp
        Src/HTTPParser.cpp
    )
    target_include_directories(router_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Include)
    target_compile_features(router_tests PRIVATE cxx_std_20)
    add_test(NAME router_tests COMMAND router_tests)

    add_executable(static_file_handler_tests
        Tests/StaticFileHandlerTests.cpp
        Src/StaticFileHandler.cpp
        Src/HTTPResponse.cpp
    )
    target_include_directories(static_file_handler_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Include)
    target_compile_features(static_file_handler_tests PRIVATE cxx_std_20)
    add_test(NAME static_file_handler_tests COMMAND static_file_handler_tests)

    # concurrency harness (Lesson 0, Phase 10): public API + raw-socket clients
    add_executable(server_concurrency_tests Tests/ServerConcurrencyTests.cpp)
    target_link_libraries(server_concurrency_tests PRIVATE http_server::http_server)
    add_test(NAME server_concurrency_tests COMMAND server_concurrency_tests)
endif()

# --- Install / package -----------------------------------------------------
# Install only the public API headers. Internal headers (HTTPParser.hpp,
# StaticFileHandler.hpp, compat shims) stay in the source tree.
install(TARGETS http_server
    EXPORT http_serverTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

install(DIRECTORY Include/http DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

install(EXPORT http_serverTargets
    FILE http_serverTargets.cmake
    NAMESPACE http_server::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/http_server
)

include(CMakePackageConfigHelpers)

write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/http_serverConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)

configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/CMake/http_serverConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/http_serverConfig.cmake"
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/http_server
)

install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/http_serverConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/http_serverConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/http_server
)
