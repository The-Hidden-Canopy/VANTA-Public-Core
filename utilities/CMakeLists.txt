cmake_minimum_required(VERSION 3.25)
project(VantaUtilities VERSION 0.1.0 LANGUAGES CXX)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CTest)
if(NOT TARGET VantaFoundation::Foundation)
  find_package(VantaFoundation 0.1 CONFIG REQUIRED)
endif()
find_package(Threads REQUIRED)
add_library(vanta_utilities STATIC
  src/input_mapping.cpp
  src/input_rebind.cpp
  src/blob_store.cpp
  src/resumable_transfer.cpp
  src/platform/file_io.cpp
  src/language/buffer_leases.cpp
  src/language/runtime_language.cpp
  src/asset_file_watch.cpp
  src/midi.cpp
  src/mp4.cpp
  src/entity_registry.cpp
  src/input.cpp
  src/net_socket_transport.cpp
  src/net_native_socket_transport.cpp
  src/json.cpp
  src/asset_reference.cpp
  src/project/additive_import.cpp
  src/ui/text.cpp
  src/ui/file_browser.cpp
  src/filmclock_rational_time.cpp
  src/audio_automation.cpp
  src/audio_mix_snapshot.cpp
  src/audio_transport.cpp
  src/audio_source_registry.cpp
)
add_library(VantaUtilities::Utilities ALIAS vanta_utilities)
set_target_properties(vanta_utilities PROPERTIES EXPORT_NAME Utilities)
target_compile_features(vanta_utilities PUBLIC cxx_std_20)
target_include_directories(vanta_utilities PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include> $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(vanta_utilities PUBLIC VantaFoundation::Foundation Threads::Threads)
if(WIN32)
  target_link_libraries(vanta_utilities PRIVATE ws2_32)
  target_compile_definitions(vanta_utilities PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
if(BUILD_TESTING)
  file(GLOB_RECURSE utility_public_headers RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}/include" "${CMAKE_CURRENT_SOURCE_DIR}/include/*.hpp")
  set(utility_header_checks)
  foreach(header IN LISTS utility_public_headers)
    string(MAKE_C_IDENTIFIER "${header}" header_id)
    set(check "${CMAKE_CURRENT_BINARY_DIR}/header_checks/${header_id}.cpp")
    file(WRITE "${check}" "#include \"${header}\"\n")
    list(APPEND utility_header_checks "${check}")
  endforeach()
  add_library(utilities_header_checks OBJECT ${utility_header_checks})
  target_link_libraries(utilities_header_checks PRIVATE VantaUtilities::Utilities)
  foreach(leaf IN ITEMS storage_leaf language_leaf resumable_transfer)
    add_executable(utilities_${leaf} tests/${leaf}_tests.cpp)
    target_link_libraries(utilities_${leaf} PRIVATE VantaUtilities::Utilities)
    add_test(NAME utilities_${leaf} COMMAND utilities_${leaf} "${CMAKE_CURRENT_BINARY_DIR}")
  endforeach()
  add_executable(utilities_file_watch tests/file_watch_tests.cpp)
  target_link_libraries(utilities_file_watch PRIVATE VantaUtilities::Utilities)
  add_test(NAME utilities_file_watch COMMAND utilities_file_watch "${CMAKE_CURRENT_BINARY_DIR}")
  add_executable(utilities_midi tests/midi_tests.cpp)
  target_link_libraries(utilities_midi PRIVATE VantaUtilities::Utilities)
  add_test(NAME utilities_midi COMMAND utilities_midi)
  add_executable(utilities_mp4_container tests/mp4_container_tests.cpp)
  target_link_libraries(utilities_mp4_container PRIVATE VantaUtilities::Utilities)
  add_test(NAME utilities_mp4_container COMMAND utilities_mp4_container)
  add_executable(utilities_entity_store tests/entity_store_tests.cpp)
  target_link_libraries(utilities_entity_store PRIVATE VantaUtilities::Utilities)
  add_test(NAME utilities_entity_store COMMAND utilities_entity_store)
  add_executable(utilities_input tests/input_tests.cpp)
  target_link_libraries(utilities_input PRIVATE VantaUtilities::Utilities)
  add_test(NAME utilities_input COMMAND utilities_input)
  add_executable(utilities_asset_reference tests/asset_reference_tests.cpp)
  target_link_libraries(utilities_asset_reference PRIVATE VantaUtilities::Utilities)
  add_test(NAME utilities_asset_reference COMMAND utilities_asset_reference)
  add_executable(utilities_additive_import tests/additive_import_tests.cpp)
  target_link_libraries(utilities_additive_import PRIVATE VantaUtilities::Utilities)
  add_test(NAME utilities_additive_import COMMAND utilities_additive_import)
  add_executable(utilities_file_browser tests/file_browser_tests.cpp)
  target_link_libraries(utilities_file_browser PRIVATE VantaUtilities::Utilities)
  add_test(NAME utilities_file_browser COMMAND utilities_file_browser)
  add_executable(utilities_film_003_filmclock tests/film_003_filmclock_tests.cpp)
  target_link_libraries(utilities_film_003_filmclock PRIVATE VantaUtilities::Utilities)
  add_test(NAME utilities_film_003_filmclock COMMAND utilities_film_003_filmclock)
  add_executable(utilities_audio_automation tests/audio_automation_tests.cpp)
  target_link_libraries(utilities_audio_automation PRIVATE VantaUtilities::Utilities)
  add_test(NAME utilities_audio_automation COMMAND utilities_audio_automation)
  add_executable(utilities_audio_mix_snapshot tests/audio_mix_snapshot_tests.cpp)
  target_link_libraries(utilities_audio_mix_snapshot PRIVATE VantaUtilities::Utilities)
  add_test(NAME utilities_audio_mix_snapshot COMMAND utilities_audio_mix_snapshot)
  add_executable(utilities_audio_transport tests/audio_transport_tests.cpp)
  target_link_libraries(utilities_audio_transport PRIVATE VantaUtilities::Utilities)
  add_test(NAME utilities_audio_transport COMMAND utilities_audio_transport)
  add_executable(utilities_audio_source_registry tests/audio_source_registry_tests.cpp)
  target_link_libraries(utilities_audio_source_registry PRIVATE VantaUtilities::Utilities)
  add_test(NAME utilities_audio_source_registry COMMAND utilities_audio_source_registry)
  add_executable(utilities_json_text tests/json_text_tests.cpp)
  target_link_libraries(utilities_json_text PRIVATE VantaUtilities::Utilities)
  add_test(NAME utilities_json_text COMMAND utilities_json_text)
  add_executable(utilities_wire_transport tests/wire_transport_tests.cpp)
  target_link_libraries(utilities_wire_transport PRIVATE VantaUtilities::Utilities)
  add_test(NAME utilities_wire_transport COMMAND utilities_wire_transport)
endif()
install(TARGETS vanta_utilities EXPORT VantaUtilitiesTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT VantaUtilitiesTargets NAMESPACE VantaUtilities:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VantaUtilities)
configure_package_config_file(cmake/VantaUtilitiesConfig.cmake.in ${CMAKE_CURRENT_BINARY_DIR}/VantaUtilitiesConfig.cmake INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VantaUtilities)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/VantaUtilitiesConfigVersion.cmake VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/VantaUtilitiesConfig.cmake ${CMAKE_CURRENT_BINARY_DIR}/VantaUtilitiesConfigVersion.cmake DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VantaUtilities)

if(BUILD_TESTING)
  foreach(test IN ITEMS processed_tick_metrics path_util)
    add_executable(utility_${test} tests/${test}_tests.cpp)
    target_link_libraries(utility_${test} PRIVATE VantaUtilities::Utilities)
    add_test(NAME utility_${test} COMMAND utility_${test})
  endforeach()
endif()

if(BUILD_TESTING)
  add_executable(utilities_input_profile tests/input_profile_tests.cpp)
  target_link_libraries(utilities_input_profile PRIVATE VantaUtilities::Utilities)
  add_test(NAME utilities_input_profile COMMAND utilities_input_profile)
endif()

if(BUILD_TESTING)
  add_executable(utilities_text_buffer_safety tests/text_buffer_safety_tests.cpp)
  target_link_libraries(utilities_text_buffer_safety PRIVATE VantaUtilities::Utilities)
  add_test(NAME utilities_text_buffer_safety COMMAND utilities_text_buffer_safety)
endif()

if(BUILD_TESTING)
  add_executable(utilities_numeric_portability tests/numeric_portability_tests.cpp)
  target_link_libraries(utilities_numeric_portability PRIVATE VantaUtilities::Utilities)
  add_test(NAME utilities_numeric_portability COMMAND utilities_numeric_portability)
endif()

# BEGIN VANTA_PUBLIC_LEGAL
install(FILES
  "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
  "${CMAKE_CURRENT_SOURCE_DIR}/OPEN_CANOPY_CONTRACT.md"
  "${CMAKE_CURRENT_SOURCE_DIR}/ATTRIBUTION.md"
  DESTINATION "${CMAKE_INSTALL_DATADIR}/vanta-utilities/legal"
  COMPONENT vanta_legal)
# END VANTA_PUBLIC_LEGAL
