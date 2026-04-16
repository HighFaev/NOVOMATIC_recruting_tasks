cmake_minimum_required(VERSION 3.20)

project(task3_log_analyzer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(log_analyzer
    src/log_analyzer.cpp
)

target_include_directories(log_analyzer
    PUBLIC
        include
)

add_executable(log_analyzer_app
    src/log_analyzer_app.cpp
)

target_link_libraries(log_analyzer_app
    PRIVATE
        log_analyzer
)

option(LOG_ANALYZER_BUILD_TESTS "Build log analyzer tests" ON)

if (LOG_ANALYZER_BUILD_TESTS)
    enable_testing()
    find_package(GTest CONFIG REQUIRED)

    add_executable(log_analyzer_tests
        tests/log_analyzer_tests.cpp
    )

    target_link_libraries(log_analyzer_tests
        PRIVATE
            log_analyzer
            GTest::gtest_main
    )

    add_test(NAME log_analyzer_tests COMMAND log_analyzer_tests)
endif()

