cmake_minimum_required(VERSION 3.20)

project(consume_http_server LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# This project simulates "a separate C++ program" consuming the installed
# library. Configure it after installing http_server somewhere, e.g.:
#
#   cmake -S . -B build -DCMAKE_PREFIX_PATH=/path/to/install
#   cmake --build build
#
find_package(http_server CONFIG REQUIRED)

add_executable(consume_main Main.cpp)
target_link_libraries(consume_main PRIVATE http_server::http_server)
