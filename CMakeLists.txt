cmake_minimum_required(VERSION 3.25)
project(VantaPublicCore VERSION 0.1.0 LANGUAGES C CXX)
include(CTest)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
add_subdirectory(foundation)
add_subdirectory(sdk)
add_subdirectory(utilities)
add_subdirectory(ui)
if(WIN32)
  add_subdirectory(windows)
endif()
add_subdirectory(formats)
add_subdirectory(runtime)
add_subdirectory(renderer)
add_library(vanta_public_core INTERFACE)
add_library(VantaPublicCore::Core ALIAS vanta_public_core)
set_target_properties(vanta_public_core PROPERTIES EXPORT_NAME Core)
target_link_libraries(vanta_public_core INTERFACE VantaPublicRuntime::Runtime VantaPublicRenderer::Renderer)
install(TARGETS vanta_public_core EXPORT VantaPublicCoreTargets)
install(EXPORT VantaPublicCoreTargets NAMESPACE VantaPublicCore::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VantaPublicCore)
configure_package_config_file(cmake/VantaPublicCoreConfig.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/VantaPublicCoreConfig.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VantaPublicCore)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/VantaPublicCoreConfigVersion.cmake
  VERSION 0.1.0 COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/VantaPublicCoreConfig.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/VantaPublicCoreConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VantaPublicCore)
add_subdirectory(examples/runtime-renderer)
if(BUILD_TESTING)
  find_package(Python3 COMPONENTS Interpreter QUIET)
  if(Python3_Interpreter_FOUND)
    add_test(NAME public_manifest
      COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tools/verify_manifest.py ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME public_manifest_verifier
      COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tools/test_verify_manifest.py)
  endif()
endif()
