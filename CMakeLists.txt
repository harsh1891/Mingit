cmake_minimum_required(VERSION 3.16)

project(MiniGitPP VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(minigit
    src/main.cpp
    src/MiniGit.cpp
)

target_include_directories(minigit PRIVATE include)

if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_link_libraries(minigit PRIVATE stdc++fs)
endif()

if (MSVC)
    target_compile_options(minigit PRIVATE /W4)
else()
    target_compile_options(minigit PRIVATE -Wall -Wextra -pedantic)
endif()
