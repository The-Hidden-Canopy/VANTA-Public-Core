cmake_minimum_required(VERSION 3.25)
project(VantaFormats VERSION 0.1.0 LANGUAGES CXX)
include(CTest)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
add_library(vanta_formats STATIC src/xio/usd_layer.cpp src/xio/gltf_container.cpp
  src/image/photo_metadata.cpp src/image/print_boxes.cpp src/font_metadata.cpp src/bwf_metadata.cpp src/stored_zip.cpp src/xml_structure.cpp src/caption_text.cpp src/pdf_syntax.cpp src/wavefront_records.cpp)
add_library(VantaFormats::Formats ALIAS vanta_formats)
set_target_properties(vanta_formats PROPERTIES EXPORT_NAME Formats)
target_compile_features(vanta_formats PUBLIC cxx_std_20)
target_include_directories(vanta_formats PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include> $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
if(MSVC)
  target_compile_options(vanta_formats PUBLIC /utf-8)
endif()
if(BUILD_TESTING)
  foreach(test IN ITEMS usd_layer usd_layer_bounds image_photo_metadata image_print_boxes print_box_bounds gltf_container font_metadata bwf_metadata stored_zip xml_structure caption_text pdf_syntax wavefront_records)
    add_executable(format_${test} tests/${test}_tests.cpp)
    target_link_libraries(format_${test} PRIVATE VantaFormats::Formats)
    add_test(NAME format_${test} COMMAND format_${test})
  endforeach()
  file(GLOB_RECURSE headers RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}/include" "${CMAKE_CURRENT_SOURCE_DIR}/include/*.hpp")
  set(checks)
  foreach(header IN LISTS headers)
    string(MAKE_C_IDENTIFIER "${header}" id)
    set(check "${CMAKE_CURRENT_BINARY_DIR}/header_checks/${id}.cpp")
    file(WRITE "${check}" "#include \"${header}\"\n")
    list(APPEND checks "${check}")
  endforeach()
  add_library(formats_header_checks OBJECT ${checks})
  target_link_libraries(formats_header_checks PRIVATE VantaFormats::Formats)
endif()
install(TARGETS vanta_formats EXPORT VantaFormatsTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT VantaFormatsTargets NAMESPACE VantaFormats:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VantaFormats)
configure_package_config_file(cmake/VantaFormatsConfig.cmake.in ${CMAKE_CURRENT_BINARY_DIR}/VantaFormatsConfig.cmake INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VantaFormats)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/VantaFormatsConfigVersion.cmake VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/VantaFormatsConfig.cmake ${CMAKE_CURRENT_BINARY_DIR}/VantaFormatsConfigVersion.cmake DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VantaFormats)

# BEGIN VANTA_PUBLIC_LEGAL
install(FILES
  "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
  "${CMAKE_CURRENT_SOURCE_DIR}/OPEN_CANOPY_CONTRACT.md"
  "${CMAKE_CURRENT_SOURCE_DIR}/ATTRIBUTION.md"
  DESTINATION "${CMAKE_INSTALL_DATADIR}/vanta-formats/legal"
  COMPONENT vanta_legal)
# END VANTA_PUBLIC_LEGAL
