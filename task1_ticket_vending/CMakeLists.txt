cmake_minimum_required(VERSION 3.20)

project(task1_ticket_vending LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(ticket_vending
    src/ticket_vending.cpp
    src/change_dispenser.cpp
    src/tcp_socket.cpp
)

target_include_directories(ticket_vending
    PUBLIC
        include
)

if (WIN32)
    target_link_libraries(ticket_vending PUBLIC ws2_32)
endif()

add_executable(ticket_vending_server
    src/ticket_vending_server.cpp
)
target_link_libraries(ticket_vending_server PRIVATE ticket_vending)

add_executable(ticket_vending_client
    src/ticket_vending_client.cpp
)
target_link_libraries(ticket_vending_client PRIVATE ticket_vending)

option(TICKET_VENDING_BUILD_TESTS "Build ticket vending tests" ON)

if (TICKET_VENDING_BUILD_TESTS)
    enable_testing()
    find_package(GTest CONFIG REQUIRED)

    add_executable(ticket_vending_tests
        tests/ticket_vending_tests.cpp
        tests/network_tests.cpp
    )

    target_link_libraries(ticket_vending_tests
        PRIVATE
            ticket_vending
            GTest::gtest_main
    )
    add_test(NAME ticket_vending_tests COMMAND ticket_vending_tests)
endif()
