cmake_minimum_required(VERSION 3.20)

project(Novomatic_Test LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(CTest)

add_subdirectory(task1_ticket_vending)
add_subdirectory(task2_blueprint_autolayout)
add_subdirectory(task3_log_analyzer)

