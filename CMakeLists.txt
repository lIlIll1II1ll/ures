cmake_minimum_required(VERSION 3.16)

project(ures
    VERSION 0.1.0
    DESCRIPTION "User-Centric Residual Echo Suppression"
    LANGUAGES CXX)

add_library(ures STATIC
    src/ures.cpp)

target_include_directories(ures
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>)

target_compile_features(ures PUBLIC cxx_std_17)

if(MSVC)
    target_compile_options(ures PRIVATE /W4)
else()
    target_compile_options(ures PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(ures_wav_demo
    tools/ures_wav_demo.cpp)
target_link_libraries(ures_wav_demo PRIVATE ures)

add_executable(ures_smoke_test
    tests/ures_smoke_test.cpp)
target_link_libraries(ures_smoke_test PRIVATE ures)

enable_testing()
add_test(NAME ures_smoke_test COMMAND ures_smoke_test)
