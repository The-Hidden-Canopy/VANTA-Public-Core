cmake_minimum_required(VERSION 3.25)
project(VantaPublicAudio VERSION 0.1.0 LANGUAGES CXX)
include(CTest)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
if(NOT TARGET VantaPublicRuntime::Runtime)
  find_package(VantaPublicRuntime 0.1 CONFIG REQUIRED)
endif()
add_library(vanta_public_audio STATIC src/audio.cpp src/runtime_audio.cpp src/output.cpp)
add_library(VantaPublicAudio::Audio ALIAS vanta_public_audio)
set_target_properties(vanta_public_audio PROPERTIES EXPORT_NAME Audio)
target_compile_features(vanta_public_audio PUBLIC cxx_std_20)
target_include_directories(vanta_public_audio PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(vanta_public_audio PUBLIC VantaPublicRuntime::Runtime)
if(WIN32)
  target_link_libraries(vanta_public_audio PRIVATE winmm)
endif()
if(MSVC)
  target_compile_options(vanta_public_audio PRIVATE /W4 /permissive- /utf-8)
else()
  target_compile_options(vanta_public_audio PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
endif()
add_subdirectory(examples)
if(BUILD_TESTING)
  add_executable(public_audio_tests tests/audio_tests.cpp)
  target_link_libraries(public_audio_tests PRIVATE VantaPublicAudio::Audio)
  add_test(NAME public_audio COMMAND public_audio_tests)
  if(WIN32)
    add_executable(public_audio_device_tests tests/device_tests.cpp)
    target_link_libraries(public_audio_device_tests PRIVATE VantaPublicAudio::Audio winmm)
    add_test(NAME public_audio_device_lifecycle COMMAND public_audio_device_tests)
  endif()
  foreach(header IN ITEMS audio runtime_audio)
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/${header}_header.cpp" "#include <vanta/public_audio/${header}.hpp>\n")
    add_library(public_${header}_header OBJECT "${CMAKE_CURRENT_BINARY_DIR}/${header}_header.cpp")
    target_link_libraries(public_${header}_header PRIVATE VantaPublicAudio::Audio)
  endforeach()
endif()
install(TARGETS vanta_public_audio EXPORT VantaPublicAudioTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY examples/ DESTINATION ${CMAKE_INSTALL_DATADIR}/vanta-public-audio/examples)
install(EXPORT VantaPublicAudioTargets NAMESPACE VantaPublicAudio:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VantaPublicAudio)
configure_package_config_file(cmake/VantaPublicAudioConfig.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/VantaPublicAudioConfig.cmake INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VantaPublicAudio)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/VantaPublicAudioConfigVersion.cmake VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/VantaPublicAudioConfig.cmake ${CMAKE_CURRENT_BINARY_DIR}/VantaPublicAudioConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VantaPublicAudio)

# BEGIN VANTA_PUBLIC_LEGAL
install(FILES
  "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
  "${CMAKE_CURRENT_SOURCE_DIR}/OPEN_CANOPY_CONTRACT.md"
  "${CMAKE_CURRENT_SOURCE_DIR}/ATTRIBUTION.md"
  DESTINATION "${CMAKE_INSTALL_DATADIR}/vanta-public-audio/legal"
  COMPONENT vanta_legal)
# END VANTA_PUBLIC_LEGAL
