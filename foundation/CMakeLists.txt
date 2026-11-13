cmake_minimum_required(VERSION 3.23)
include(cmake/VantaPublicCoreVersion.cmake)
vanta_public_core_read_version("${CMAKE_CURRENT_SOURCE_DIR}/include/vanta/public_core/version.hpp" VANTA_PUBLIC_CORE_RELEASE_VERSION)
project(VantaFoundation VERSION "${VANTA_PUBLIC_CORE_RELEASE_VERSION}" LANGUAGES CXX)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CTest)
find_package(Threads REQUIRED)
add_library(vanta_foundation STATIC
  src/version.cpp
  src/status.cpp
  src/sha256.cpp
  src/platform/common/clock.cpp
  src/platform/common/dynamic_library.cpp
  src/platform/common/gamepad.cpp
  src/platform/common/platform.cpp
  src/platform/common/process.cpp
)
add_library(VantaFoundation::Foundation ALIAS vanta_foundation)
set_target_properties(vanta_foundation PROPERTIES EXPORT_NAME Foundation)
target_compile_features(vanta_foundation PUBLIC cxx_std_20)
target_include_directories(vanta_foundation PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(vanta_foundation PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
if(WIN32)
  target_sources(vanta_foundation PRIVATE src/platform/windows/win32_platform.cpp)
  target_compile_definitions(vanta_foundation PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(vanta_foundation PRIVATE user32 shell32 xinput9_1_0)
endif()
if(MSVC)
  target_compile_options(vanta_foundation PRIVATE /W4 /permissive-)
endif()
if(BUILD_TESTING)
  foreach(test IN ITEMS core_regression platform_process gamepad version)
    add_executable(${test}_tests tests/${test}_tests.cpp)
    target_link_libraries(${test}_tests PRIVATE VantaFoundation::Foundation Threads::Threads)
    add_test(NAME ${test} COMMAND ${test}_tests)
  endforeach()
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/version_header_check.cpp" "#include <vanta/public_core/version.hpp>\n")
  add_library(public_core_version_header_check OBJECT "${CMAKE_CURRENT_BINARY_DIR}/version_header_check.cpp")
  target_link_libraries(public_core_version_header_check PRIVATE VantaFoundation::Foundation)
  add_test(NAME public_core_version_metadata COMMAND "${CMAKE_COMMAND}"
    "-DVANTA_PUBLIC_CORE_SOURCE_ROOT=${CMAKE_CURRENT_SOURCE_DIR}/.."
    "-DVANTA_FOUNDATION_CONFIGURED_VERSION=${PROJECT_VERSION}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/version_consistency.cmake")
  add_test(NAME public_core_version_metadata_regression COMMAND "${CMAKE_COMMAND}"
    "-DTEST_WORK=${CMAKE_CURRENT_BINARY_DIR}/version-metadata-tests"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/version_consistency_tests.cmake")
endif()
install(TARGETS vanta_foundation EXPORT VantaFoundationTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT VantaFoundationTargets FILE VantaFoundationTargets.cmake NAMESPACE VantaFoundation:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VantaFoundation)
configure_package_config_file(cmake/VantaFoundationConfig.cmake.in ${CMAKE_CURRENT_BINARY_DIR}/VantaFoundationConfig.cmake INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VantaFoundation)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/VantaFoundationConfigVersion.cmake VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/VantaFoundationConfig.cmake ${CMAKE_CURRENT_BINARY_DIR}/VantaFoundationConfigVersion.cmake DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VantaFoundation)

# BEGIN VANTA_PUBLIC_LEGAL
install(FILES
  "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
  "${CMAKE_CURRENT_SOURCE_DIR}/OPEN_CANOPY_CONTRACT.md"
  "${CMAKE_CURRENT_SOURCE_DIR}/ATTRIBUTION.md"
  DESTINATION "${CMAKE_INSTALL_DATADIR}/vanta-foundation/legal"
  COMPONENT vanta_legal)
# END VANTA_PUBLIC_LEGAL
