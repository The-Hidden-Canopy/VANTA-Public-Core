# Public C++23 helper for installed SDKs and the engine superproject.
set(VANTA_CPP_GAME_SDK_INCLUDE_DIR "${CMAKE_CURRENT_LIST_DIR}/../include")

function(vanta_add_cpp_game target)
    target_compile_features(${target} PRIVATE cxx_std_23)
    if(TARGET Vanta::Game)
        target_link_libraries(${target} PRIVATE Vanta::Game)
    else()
        target_include_directories(${target} PRIVATE "${VANTA_CPP_GAME_SDK_INCLUDE_DIR}")
        target_link_libraries(${target} PRIVATE vanta_cpp_game_sdk)
    endif()
endfunction()
