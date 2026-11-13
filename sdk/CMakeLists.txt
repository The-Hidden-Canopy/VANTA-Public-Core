cmake_minimum_required(VERSION 3.25)
project(VantaSDK VERSION 0.1.0 LANGUAGES C CXX)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CTest)
add_library(vanta_public_contracts INTERFACE)
set_target_properties(vanta_public_contracts PROPERTIES EXPORT_NAME Contracts)
target_compile_features(vanta_public_contracts INTERFACE cxx_std_20)
target_include_directories(vanta_public_contracts INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include> $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/packages/vanta-cpp/include> $<INSTALL_INTERFACE:include>)
add_library(Vanta::Contracts ALIAS vanta_public_contracts)
add_library(vanta_public_support INTERFACE)
set_target_properties(vanta_public_support PROPERTIES EXPORT_NAME Support)
target_link_libraries(vanta_public_support INTERFACE vanta_public_contracts)
add_library(Vanta::Support ALIAS vanta_public_support)
add_library(vanta_public_game INTERFACE)
set_target_properties(vanta_public_game PROPERTIES EXPORT_NAME Game)
target_link_libraries(vanta_public_game INTERFACE vanta_public_support)
add_library(Vanta::Game ALIAS vanta_public_game)
install(DIRECTORY include/ packages/vanta-cpp/include/ DESTINATION include)
install(TARGETS vanta_public_contracts vanta_public_support vanta_public_game EXPORT VantaSDKTargets)
install(EXPORT VantaSDKTargets NAMESPACE Vanta:: DESTINATION lib/cmake/VantaSDK)
configure_package_config_file(VantaSDKConfig.cmake.in ${CMAKE_CURRENT_BINARY_DIR}/VantaSDKConfig.cmake INSTALL_DESTINATION lib/cmake/VantaSDK)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/VantaSDKConfigVersion.cmake VERSION ${PROJECT_VERSION} COMPATIBILITY SameMinorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/VantaSDKConfig.cmake ${CMAKE_CURRENT_BINARY_DIR}/VantaSDKConfigVersion.cmake packages/vanta-cpp/cmake/VantaGame.cmake DESTINATION lib/cmake/VantaSDK)
install(DIRECTORY templates/cpp-game/ DESTINATION share/vanta-sdk/examples/cpp-game)
install(DIRECTORY examples/plugin/ DESTINATION share/vanta-sdk/examples/plugin)
if(BUILD_TESTING)
 add_executable(local_services tests/local_services_tests.cpp)
 target_link_libraries(local_services PRIVATE Vanta::Game)
 add_test(NAME local_services COMMAND local_services)
 add_subdirectory(examples/plugin)
endif()

# BEGIN VANTA_PUBLIC_LEGAL
install(FILES
  "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
  "${CMAKE_CURRENT_SOURCE_DIR}/OPEN_CANOPY_CONTRACT.md"
  "${CMAKE_CURRENT_SOURCE_DIR}/ATTRIBUTION.md"
  DESTINATION "${CMAKE_INSTALL_DATADIR}/vanta-sdk/legal"
  COMPONENT vanta_legal)
# END VANTA_PUBLIC_LEGAL
