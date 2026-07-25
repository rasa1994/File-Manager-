cmake_minimum_required(VERSION 3.28)

project(CopyFinder LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if (MSVC)
    add_compile_options(/W4 /WX /permissive-)
else()
    add_compile_options(-Wall -Wextra -Wpedantic -Werror)
endif()

find_package(GTest CONFIG REQUIRED)

add_executable(CopyFinder)
target_sources(CopyFinder
    PRIVATE
        CopyFinder/Main.cpp
        CopyFinder/Tests.cpp
    PUBLIC
        FILE_SET CXX_MODULES FILES
            CopyFinder/CopyFinderModule.ixx
)
target_link_libraries(CopyFinder PRIVATE GTest::gtest)

enable_testing()
add_test(NAME CopyFinderSelfTests COMMAND CopyFinder)
