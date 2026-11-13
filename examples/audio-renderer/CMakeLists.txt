cmake_minimum_required(VERSION 3.25)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(VantaPublicAudioRendererExample LANGUAGES CXX)
  include(CTest)
endif()
if(NOT TARGET VantaPublicAudio::Audio)
  find_package(VantaPublicAudio 0.1 CONFIG REQUIRED)
endif()
if(NOT TARGET VantaPublicRenderer::Renderer)
  find_package(VantaPublicRenderer 0.1 CONFIG REQUIRED)
endif()
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
add_library(vanta_public_audio_render_loop INTERFACE)
add_library(VantaPublicAudioRender::Loop ALIAS vanta_public_audio_render_loop)
set_target_properties(vanta_public_audio_render_loop PROPERTIES EXPORT_NAME Loop)
target_compile_features(vanta_public_audio_render_loop INTERFACE cxx_std_20)
target_include_directories(vanta_public_audio_render_loop INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(vanta_public_audio_render_loop INTERFACE VantaPublicAudio::Audio VantaPublicRenderer::Renderer)
add_executable(vanta_public_audio_render_coordinator coordinator_demo.cpp)
target_link_libraries(vanta_public_audio_render_coordinator PRIVATE VantaPublicAudioRender::Loop)
add_executable(vanta_public_audio_renderer_demo main.cpp)
target_link_libraries(vanta_public_audio_renderer_demo PRIVATE VantaPublicAudio::Audio VantaPublicRenderer::Renderer)
if(BUILD_TESTING)
  add_test(NAME public_audio_renderer_loop COMMAND vanta_public_audio_renderer_demo)
  add_executable(public_audio_renderer_tests tests.cpp)
  target_link_libraries(public_audio_renderer_tests PRIVATE VantaPublicAudio::Audio VantaPublicRenderer::Renderer)
  add_test(NAME public_audio_renderer_recovery COMMAND public_audio_renderer_tests)
  add_test(NAME public_audio_render_coordinator_demo COMMAND vanta_public_audio_render_coordinator)
  add_executable(public_audio_render_coordinator_tests coordinator_tests.cpp)
  target_link_libraries(public_audio_render_coordinator_tests PRIVATE VantaPublicAudioRender::Loop)
  add_test(NAME public_audio_render_coordinator COMMAND public_audio_render_coordinator_tests)
  add_executable(public_audio_render_output_tests output_integration_tests.cpp)
  target_link_libraries(public_audio_render_output_tests PRIVATE VantaPublicAudioRender::Loop)
  add_test(NAME public_audio_render_output COMMAND public_audio_render_output_tests)
  add_executable(public_audio_render_output_pump_tests output_pump_tests.cpp)
  target_link_libraries(public_audio_render_output_pump_tests PRIVATE VantaPublicAudioRender::Loop)
  add_test(NAME public_audio_render_output_pump COMMAND public_audio_render_output_pump_tests)
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/output_pump_header_check.cpp" "#include <vanta/public_audio_render/output_pump.hpp>\n")
  add_library(public_audio_render_output_pump_header_check OBJECT "${CMAKE_CURRENT_BINARY_DIR}/output_pump_header_check.cpp")
  target_link_libraries(public_audio_render_output_pump_header_check PRIVATE VantaPublicAudioRender::Loop)
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/loop_header_check.cpp" "#include <vanta/public_audio_render/loop.hpp>\n")
  add_library(public_audio_render_loop_header_check OBJECT "${CMAKE_CURRENT_BINARY_DIR}/loop_header_check.cpp")
  target_link_libraries(public_audio_render_loop_header_check PRIVATE VantaPublicAudioRender::Loop)
endif()
install(TARGETS vanta_public_audio_render_loop EXPORT VantaPublicAudioRenderTargets)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT VantaPublicAudioRenderTargets NAMESPACE VantaPublicAudioRender::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VantaPublicAudioRender)
configure_package_config_file(cmake/VantaPublicAudioRenderConfig.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/VantaPublicAudioRenderConfig.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VantaPublicAudioRender)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/VantaPublicAudioRenderConfigVersion.cmake
  VERSION 0.1.0 COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/VantaPublicAudioRenderConfig.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/VantaPublicAudioRenderConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VantaPublicAudioRender)
install(FILES LICENSE OPEN_CANOPY_CONTRACT.md ATTRIBUTION.md CMakeLists.txt README.md support.hpp main.cpp tests.cpp coordinator_demo.cpp coordinator_tests.cpp output_integration_tests.cpp output_pump_tests.cpp
  DESTINATION share/vanta-public-core/examples/audio-renderer)
install(DIRECTORY include cmake DESTINATION share/vanta-public-core/examples/audio-renderer)

# BEGIN VANTA_PUBLIC_LEGAL
install(FILES
  "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
  "${CMAKE_CURRENT_SOURCE_DIR}/OPEN_CANOPY_CONTRACT.md"
  "${CMAKE_CURRENT_SOURCE_DIR}/ATTRIBUTION.md"
  DESTINATION "${CMAKE_INSTALL_DATADIR}/vanta-public-audio-render/legal"
  COMPONENT vanta_legal)
# END VANTA_PUBLIC_LEGAL
