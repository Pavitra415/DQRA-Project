
cmake_minimum_required(VERSION 3.20)
project(DQRA LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

FetchContent_Declare(
    httplib
    GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
    GIT_TAG v0.18.3
)
FetchContent_MakeAvailable(httplib)

FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.12.0
)
FetchContent_MakeAvailable(nlohmann_json)

add_executable(dqra
    backend/main.cpp
    backend/csv_reader.cpp
    backend/json_reader.cpp
    backend/cleaner.cpp
)

target_include_directories(dqra PRIVATE backend)

target_link_libraries(dqra PRIVATE
    httplib::httplib
    nlohmann_json::nlohmann_json
)

if(WIN32)
    target_link_libraries(dqra PRIVATE ws2_32)
endif()
