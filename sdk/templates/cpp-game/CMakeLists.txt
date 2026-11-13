cmake_minimum_required(VERSION 3.25)
project(vanta_cpp_game_template LANGUAGES CXX)

# Standalone consumers use an installed SDK. No engine checkout is required.
if(NOT TARGET Vanta::Game AND NOT TARGET vanta_cpp_game_sdk)
    if(VANTA_ENGINE_ROOT)
        # Keep the existing private repository CLI working, but import only
        # the standalone SDK project, never the engine superproject.
        add_subdirectory("${VANTA_ENGINE_ROOT}/packages/vanta-sdk"
            "${CMAKE_BINARY_DIR}/vanta-sdk" EXCLUDE_FROM_ALL)
    else()
        find_package(VantaSDK 0.1.0 EXACT CONFIG REQUIRED)
    endif()
endif()
if(NOT COMMAND vanta_add_cpp_game)
    include("${VANTA_ENGINE_ROOT}/packages/vanta-cpp/cmake/VantaGame.cmake")
endif()
add_executable(vanta_cpp_game main.cpp)
vanta_add_cpp_game(vanta_cpp_game)
