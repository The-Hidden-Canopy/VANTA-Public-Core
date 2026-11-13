# Embeds a binary file as a constexpr byte array in a generated C++ header.
# Required -D arguments:
#   INPUT_FILE   path to the binary file
#   OUTPUT_FILE  path of the generated header (parent must exist)
#   ARRAY_NAME   identifier of the generated array

if(NOT DEFINED INPUT_FILE OR NOT DEFINED OUTPUT_FILE OR NOT DEFINED ARRAY_NAME)
    message(FATAL_ERROR "embed_binary.cmake requires INPUT_FILE, OUTPUT_FILE and ARRAY_NAME")
endif()

file(READ "${INPUT_FILE}" hex_bytes HEX)
string(LENGTH "${hex_bytes}" hex_length)
math(EXPR byte_count "${hex_length} / 2")
if(byte_count EQUAL 0)
    message(FATAL_ERROR "embed_binary.cmake requires a non-empty input file")
endif()
if(NOT ARRAY_NAME MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
    message(FATAL_ERROR "ARRAY_NAME must be a C++ identifier")
endif()
set(array_body "")
if(byte_count GREATER 0)
    string(REGEX REPLACE "(..)" "0x\\1," array_body "${hex_bytes}")
endif()

set(content
"#pragma once\n\n#include <cstddef>\n#include <cstdint>\n\nnamespace vanta::web {\n\ninline constexpr std::uint8_t ${ARRAY_NAME}[] = {\n${array_body}\n};\ninline constexpr std::size_t ${ARRAY_NAME}Size = sizeof(${ARRAY_NAME});\n\n} // namespace vanta::web\n")
file(WRITE "${OUTPUT_FILE}" "${content}")
