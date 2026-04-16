cmake_minimum_required(VERSION 3.20)

project(task2_blueprint_autolayout LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(nlohmann_json CONFIG REQUIRED)

add_library(blueprint_autolayout
    src/graph.cpp
    src/json_io.cpp
    src/layered_layout.cpp
    src/force_directed_layout.cpp
    src/svg_renderer.cpp
)

target_include_directories(blueprint_autolayout
    PUBLIC
        include
)

target_link_libraries(blueprint_autolayout
    PUBLIC
        nlohmann_json::nlohmann_json
)

add_executable(blueprint_autolayout_app
    src/blueprint_autolayout_app.cpp
)

target_link_libraries(blueprint_autolayout_app
    PRIVATE
        blueprint_autolayout
)

option(BLUEPRINT_AUTO_LAYOUT_BUILD_TESTS "Build blueprint auto layout tests" ON)
option(BLUEPRINT_AUTO_LAYOUT_BUILD_GUI "Build blueprint auto layout wxWidgets GUI" OFF)

if (BLUEPRINT_AUTO_LAYOUT_BUILD_TESTS)
    enable_testing()
    find_package(GTest CONFIG REQUIRED)

    add_executable(blueprint_autolayout_tests
        tests/blueprint_autolayout_tests.cpp
    )

    target_link_libraries(blueprint_autolayout_tests
        PRIVATE
            blueprint_autolayout
            GTest::gtest_main
    )
    add_test(NAME blueprint_autolayout_tests COMMAND blueprint_autolayout_tests)
endif()

if (BLUEPRINT_AUTO_LAYOUT_BUILD_GUI)
    # Use CMake's built-in FindwxWidgets (module mode). See conanfile.py for
    # why we don't use the Conan-generated CMake config.
    find_package(wxWidgets REQUIRED COMPONENTS core base)
    include(${wxWidgets_USE_FILE})

    # wxWidgets references png/tiff/jpeg/zlib/expat symbols from their Conan
    # packages, so we pull those in explicitly.
    find_package(PNG CONFIG REQUIRED)
    find_package(TIFF CONFIG REQUIRED)
    find_package(JPEG CONFIG REQUIRED)
    find_package(ZLIB CONFIG REQUIRED)
    find_package(expat CONFIG REQUIRED)

    add_executable(blueprint_autolayout_gui
        src/blueprint_autolayout_gui.cpp
    )

    target_include_directories(blueprint_autolayout_gui
        PRIVATE ${wxWidgets_INCLUDE_DIRS}
    )
    target_compile_definitions(blueprint_autolayout_gui
        PRIVATE ${wxWidgets_DEFINITIONS}
    )
    target_link_libraries(blueprint_autolayout_gui
        PRIVATE
            blueprint_autolayout
            ${wxWidgets_LIBRARIES}
            PNG::PNG
            TIFF::TIFF
            JPEG::JPEG
            ZLIB::ZLIB
            expat::expat
    )

    if (WIN32)
        # Don't pop the console window on Windows.
        set_target_properties(blueprint_autolayout_gui PROPERTIES WIN32_EXECUTABLE ON)
    endif()
endif()
