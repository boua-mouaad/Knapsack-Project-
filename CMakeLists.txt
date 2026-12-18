cmake_minimum_required(VERSION 3.16)
project(knapsack_project LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(knapsack_project main.cpp)

if(MSVC)
    target_compile_options(knapsack_project PRIVATE /O2)
    target_link_options(knapsack_project PRIVATE /STACK:16777216)
else()
    target_compile_options(knapsack_project PRIVATE -O3)
    target_link_options(knapsack_project PRIVATE -static -Wl,--stack,16777216)
endif()