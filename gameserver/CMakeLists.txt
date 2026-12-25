cmake_minimum_required(VERSION 3.16)
project(studio_gameserver LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(nlohmann_json 3.2.0 REQUIRED)

add_executable(studio-udp-server
    src/udp_server.cpp
)

target_compile_options(studio-udp-server PRIVATE -Wall -Wextra -O2)
target_link_libraries(studio-udp-server PRIVATE nlohmann_json::nlohmann_json)

include(CTest)
if(BUILD_TESTING)
    add_executable(udp-protocol src/udp_protocol_test.cpp)
    target_compile_options(udp-protocol PRIVATE -Wall -Wextra -O2)
    target_link_libraries(udp-protocol PRIVATE nlohmann_json::nlohmann_json)
    add_test(NAME udp-protocol COMMAND udp-protocol)
endif()
