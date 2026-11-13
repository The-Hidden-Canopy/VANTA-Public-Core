cmake_minimum_required(VERSION 3.25)
project(VantaPublicRuntime VERSION 0.1.0 LANGUAGES CXX)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CTest)
if(NOT TARGET VantaUtilities::Utilities)
  find_package(VantaUtilities 0.1 CONFIG REQUIRED)
endif()
add_library(vanta_public_runtime STATIC src/scene.cpp src/runtime.cpp)
add_library(VantaPublicRuntime::Runtime ALIAS vanta_public_runtime)
set_target_properties(vanta_public_runtime PROPERTIES EXPORT_NAME Runtime)
target_compile_features(vanta_public_runtime PUBLIC cxx_std_20)
target_include_directories(vanta_public_runtime PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(vanta_public_runtime PUBLIC VantaUtilities::Utilities)
if(MSVC)
  target_compile_options(vanta_public_runtime PRIVATE /W4 /permissive-)
else()
  target_compile_options(vanta_public_runtime PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
endif()
if(BUILD_TESTING)
  foreach(test IN ITEMS scene runtime)
    add_executable(public_${test}_tests tests/${test}_tests.cpp)
    target_link_libraries(public_${test}_tests PRIVATE VantaPublicRuntime::Runtime)
    add_test(NAME public_${test} COMMAND public_${test}_tests)
    set(header_check "${CMAKE_CURRENT_BINARY_DIR}/${test}_header.cpp")
    file(WRITE "${header_check}" "#include \"vanta/public_runtime/${test}.hpp\"\n")
    add_library(public_${test}_header OBJECT "${header_check}")
    target_link_libraries(public_${test}_header PRIVATE VantaPublicRuntime::Runtime)
  endforeach()
endif()
install(TARGETS vanta_public_runtime EXPORT VantaPublicRuntimeTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT VantaPublicRuntimeTargets NAMESPACE VantaPublicRuntime:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VantaPublicRuntime)
configure_package_config_file(cmake/VantaPublicRuntimeConfig.cmake.in ${CMAKE_CURRENT_BINARY_DIR}/VantaPublicRuntimeConfig.cmake INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VantaPublicRuntime)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/VantaPublicRuntimeConfigVersion.cmake VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/VantaPublicRuntimeConfig.cmake ${CMAKE_CURRENT_BINARY_DIR}/VantaPublicRuntimeConfigVersion.cmake DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VantaPublicRuntime)

# BEGIN VANTA_PUBLIC_LEGAL
install(FILES
  "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
  "${CMAKE_CURRENT_SOURCE_DIR}/OPEN_CANOPY_CONTRACT.md"
  "${CMAKE_CURRENT_SOURCE_DIR}/ATTRIBUTION.md"
  DESTINATION "${CMAKE_INSTALL_DATADIR}/vanta-public-runtime/legal"
  COMPONENT vanta_legal)
# END VANTA_PUBLIC_LEGAL
