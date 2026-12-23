cmake_minimum_required(VERSION 3.15...3.23)

project(CmakeConfigPackageTests LANGUAGES CXX)

# ---- Test as standalone project the exported config package ----

if(PROJECT_IS_TOP_LEVEL OR TEST_INSTALLED_VERSION)
  enable_testing()

  find_package(myproject CONFIG REQUIRED) # for intro, json2cpp_options, ...

  if(NOT TARGET myjson2cpp_options)
    message(FATAL_ERROR "Requiered config package not found!")
    return() # be strictly paranoid for Template Janitor github action! CK
  endif()
endif()

# ---- Command line regression ----

# Runs the built generator through test/cli_regression.cmake: version reporting and exit codes.
add_test(
  NAME cli.regression
  COMMAND
    "${CMAKE_COMMAND}" "-DJSON2CPP_EXECUTABLE=$<TARGET_FILE:json2cpp>" "-DJSON2CPP_EXPECTED_VERSION=${json2cpp_VERSION}"
    "-DJSON2CPP_VALID_INPUT=${CMAKE_SOURCE_DIR}/examples/test.json"
    "-DJSON2CPP_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/cli_regression" -P
    "${CMAKE_CURRENT_SOURCE_DIR}/cli_regression.cmake")

# ---- Dependencies ----

include(${Catch2_SOURCE_DIR}/extras/Catch.cmake)


set(BASE_NAME "${CMAKE_CURRENT_BINARY_DIR}/test_json")
add_custom_command(
  DEPENDS json2cpp
  OUTPUT "${BASE_NAME}_impl.hpp" "${BASE_NAME}.hpp" "${BASE_NAME}.cpp"
  COMMAND json2cpp "test_json" "${CMAKE_SOURCE_DIR}/examples/test.json" "${BASE_NAME}"
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

add_executable(tests tests.cpp "${BASE_NAME}.cpp")
target_include_directories(tests PRIVATE "${CMAKE_SOURCE_DIR}/include")
target_include_directories(tests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

target_link_libraries(tests PRIVATE json2cpp_warnings json2cpp_options Catch2::Catch2WithMain)

# automatically discover tests that are defined in catch based test files you can modify the unittests. Set TEST_PREFIX
# to whatever you want, or use different for different binaries
catch_discover_tests(
  tests
  TEST_PREFIX
  "unittests."
  REPORTER
  XML
  OUTPUT_DIR
  .
  OUTPUT_PREFIX
  "unittests."
  OUTPUT_SUFFIX
  .xml)

set(SCHEMA_BASE_NAME "${CMAKE_CURRENT_BINARY_DIR}/allof_integers_and_numbers.schema")
add_custom_command(
  DEPENDS json2cpp
  OUTPUT "${SCHEMA_BASE_NAME}_impl.hpp" "${SCHEMA_BASE_NAME}.hpp" "${SCHEMA_BASE_NAME}.cpp"
  COMMAND json2cpp "allof_integers_and_numbers_schema"
          "${CMAKE_SOURCE_DIR}/examples/allof_integers_and_numbers.schema.json" "${SCHEMA_BASE_NAME}"
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

set(INT_BASE_NAME "${CMAKE_CURRENT_BINARY_DIR}/array_integers_10_20_30_40")
add_custom_command(
  DEPENDS json2cpp
  OUTPUT "${INT_BASE_NAME}_impl.hpp" "${INT_BASE_NAME}.hpp" "${INT_BASE_NAME}.cpp"
  COMMAND json2cpp "array_integers_10_20_30_40" "${CMAKE_SOURCE_DIR}/examples/array_integers_10_20_30_40.json"
          "${INT_BASE_NAME}"
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

set(DOUBLE_BASE_NAME "${CMAKE_CURRENT_BINARY_DIR}/array_doubles_10_20_30_40")
add_custom_command(
  DEPENDS json2cpp
  OUTPUT "${DOUBLE_BASE_NAME}_impl.hpp" "${DOUBLE_BASE_NAME}.hpp" "${DOUBLE_BASE_NAME}.cpp"
  COMMAND json2cpp "array_doubles_10_20_30_40" "${CMAKE_SOURCE_DIR}/examples/array_doubles_10_20_30_40.json"
          "${DOUBLE_BASE_NAME}"
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

set(FRACTIONAL_BASE_NAME "${CMAKE_CURRENT_BINARY_DIR}/array_doubles_fractional")
add_custom_command(
  DEPENDS json2cpp
  OUTPUT "${FRACTIONAL_BASE_NAME}_impl.hpp" "${FRACTIONAL_BASE_NAME}.hpp" "${FRACTIONAL_BASE_NAME}.cpp"
  COMMAND json2cpp "array_doubles_fractional" "${CMAKE_SOURCE_DIR}/examples/array_doubles_fractional.json"
          "${FRACTIONAL_BASE_NAME}"
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

add_executable(
  valijson_tests
  valijson_tests.cpp
  ${SCHEMA_BASE_NAME}.cpp
  ${DOUBLE_BASE_NAME}.cpp
  ${FRACTIONAL_BASE_NAME}.cpp
  ${INT_BASE_NAME}.cpp)
target_include_directories(valijson_tests PRIVATE "${CMAKE_SOURCE_DIR}/include")
target_include_directories(valijson_tests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

target_link_libraries(
  valijson_tests
  PRIVATE json2cpp_warnings
          json2cpp_options)

target_link_system_libraries(
  valijson_tests
  PRIVATE Catch2::Catch2WithMain
          ValiJSON::valijson)

# automatically discover tests that are defined in catch based test files you can modify the unittests. Set TEST_PREFIX
# to whatever you want, or use different for different binaries
catch_discover_tests(
  valijson_tests
  TEST_PREFIX
  "unittests."
  REPORTER
  XML
  OUTPUT_DIR
  .
  OUTPUT_PREFIX
  "unittests."
  OUTPUT_SUFFIX
  .xml)

set(EDGE_BASE_NAME "${CMAKE_CURRENT_BINARY_DIR}/edge_values")
add_custom_command(
  DEPENDS json2cpp
  OUTPUT "${EDGE_BASE_NAME}_impl.hpp" "${EDGE_BASE_NAME}.hpp" "${EDGE_BASE_NAME}.cpp"
  COMMAND json2cpp "edge_values" "${CMAKE_SOURCE_DIR}/examples/edge_values.json" "${EDGE_BASE_NAME}"
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

set(LAYOUTS_BASE_NAME "${CMAKE_CURRENT_BINARY_DIR}/layouts")
add_custom_command(
  DEPENDS json2cpp
  OUTPUT "${LAYOUTS_BASE_NAME}_impl.hpp" "${LAYOUTS_BASE_NAME}.hpp" "${LAYOUTS_BASE_NAME}.cpp"
  COMMAND json2cpp "layouts" "${CMAKE_SOURCE_DIR}/examples/layouts.json" "${LAYOUTS_BASE_NAME}"
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

# Add a file containing a set of constexpr tests
add_executable(constexpr_tests constexpr_tests.cpp "${BASE_NAME}_impl.hpp" "${EDGE_BASE_NAME}_impl.hpp"
                               "${LAYOUTS_BASE_NAME}_impl.hpp")
target_link_libraries(constexpr_tests PRIVATE json2cpp_options json2cpp_warnings Catch2::Catch2WithMain)

target_include_directories(constexpr_tests PRIVATE "${CMAKE_SOURCE_DIR}/include")
target_include_directories(constexpr_tests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

catch_discover_tests(
  constexpr_tests
  TEST_PREFIX
  "constexpr."
  REPORTER
  XML
  OUTPUT_DIR
  .
  OUTPUT_PREFIX
  "constexpr."
  OUTPUT_SUFFIX
  .xml)

# Disable the constexpr portion of the test, and build again this allows us to have an executable that we can debug when
# things go wrong with the constexpr testing
add_executable(relaxed_constexpr_tests constexpr_tests.cpp "${BASE_NAME}_impl.hpp" "${EDGE_BASE_NAME}_impl.hpp"
                                       "${LAYOUTS_BASE_NAME}_impl.hpp")
target_link_libraries(relaxed_constexpr_tests PRIVATE json2cpp_options json2cpp_warnings Catch2::Catch2WithMain)
target_compile_definitions(relaxed_constexpr_tests PRIVATE -DCATCH_CONFIG_RUNTIME_STATIC_REQUIRE)
target_include_directories(relaxed_constexpr_tests PRIVATE "${CMAKE_SOURCE_DIR}/include")
target_include_directories(relaxed_constexpr_tests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

catch_discover_tests(
  relaxed_constexpr_tests
  TEST_PREFIX
  "relaxed_constexpr."
  REPORTER
  XML
  OUTPUT_DIR
  .
  OUTPUT_PREFIX
  "relaxed_constexpr."
  OUTPUT_SUFFIX
  .xml)

set(LARGE_ROOT_BASE "${CMAKE_CURRENT_BINARY_DIR}/large_root")
set(large_root_members)
foreach(i RANGE 127)
  list(APPEND large_root_members "\"k${i}\":\"v${i}\"")
endforeach()
string(JOIN ",\n" large_root_json ${large_root_members})
file(CONFIGURE OUTPUT "${LARGE_ROOT_BASE}.json" CONTENT "{\n${large_root_json}\n}\n" @ONLY)
add_custom_command(
  DEPENDS json2cpp "${LARGE_ROOT_BASE}.json"
  OUTPUT "${LARGE_ROOT_BASE}_impl.hpp" "${LARGE_ROOT_BASE}.hpp" "${LARGE_ROOT_BASE}.cpp"
  COMMAND json2cpp large_root "${LARGE_ROOT_BASE}.json" "${LARGE_ROOT_BASE}"
  VERBATIM)

# index(json) fixture. "values" is an indexed object with 320 entries: e0..e299 hold 281
# distinct strings (short "v<n>" for even n, long "long-value-<n>" for odd n), every entry
# with i % 16 == 9 holds the number i instead, and e300..e319 repeat the strings of e0..e19.
# More than 256 distinct strings guarantee that some share a one-byte value fingerprint.
set(VALUE_INDEX_BASE "${CMAKE_CURRENT_BINARY_DIR}/value_index")
set(value_index_members)
foreach(i RANGE 319)
  math(EXPR value_id "${i} % 300")
  math(EXPR numeric_slot "${i} % 16")
  math(EXPR long_value "${value_id} % 2")
  if(numeric_slot EQUAL 9)
    list(APPEND value_index_members "\"e${i}\":${i}")
  elseif(long_value EQUAL 1)
    list(APPEND value_index_members "\"e${i}\":\"long-value-${value_id}\"")
  else()
    list(APPEND value_index_members "\"e${i}\":\"v${value_id}\"")
  endif()
endforeach()
string(JOIN ",\n" value_index_json ${value_index_members})
string(
  CONCAT value_index_document
         "{\n\"values\":{\n${value_index_json}\n},\n"
         "\"plain\":{\"a\":\"dup\",\"b\":\"other-long-value\",\"c\":\"dup\",\"d\":\"other-long-value\",\"e\":7,\"f\":7},\n"
         "\"list\":[\"dup\",\"other-long-value\",\"dup\",\"other-long-value\",7,7],\n"
         "\"probe\":{\"hit\":\"long-value-5\",\"short_hit\":\"v4\",\"miss\":\"long-value-4\"}\n}\n")
file(CONFIGURE OUTPUT "${VALUE_INDEX_BASE}.json" CONTENT "${value_index_document}" @ONLY)
add_custom_command(
  DEPENDS json2cpp "${VALUE_INDEX_BASE}.json"
  OUTPUT "${VALUE_INDEX_BASE}_impl.hpp" "${VALUE_INDEX_BASE}.hpp" "${VALUE_INDEX_BASE}.cpp"
  COMMAND json2cpp value_index "${VALUE_INDEX_BASE}.json" "${VALUE_INDEX_BASE}"
  VERBATIM)

set(INDEX_CUTOFF_BASE "${CMAKE_CURRENT_BINARY_DIR}/index_cutoff")
set(index_cutoff_objects)
foreach(count 31 32 33 63 64)
  math(EXPR last "${count} - 1")
  set(sorted_members)
  set(mixed_members)
  foreach(i RANGE ${last})
    math(EXPR key "100 + ${i}")
    math(EXPR shuffled "100 + (${i} * 37) % 1009")
    math(EXPR kind "${i} % 3")
    list(APPEND sorted_members "\"key${key}\":${i}")
    if(kind EQUAL 0)
      list(APPEND mixed_members "\"a_long_shared_prefix_${shuffled}\":\"v${i}\"")
    elseif(kind EQUAL 1)
      list(APPEND mixed_members "\"k${shuffled}\":\"a longer string value ${i}\"")
    else()
      list(APPEND mixed_members "\"n${shuffled}\":${i}")
    endif()
  endforeach()
  string(JOIN "," sorted_json ${sorted_members})
  string(JOIN "," mixed_json ${mixed_members})
  list(APPEND index_cutoff_objects "\"sorted${count}\":{${sorted_json}}" "\"mixed${count}\":{${mixed_json}}")
endforeach()
string(JOIN ",\n" index_cutoff_json ${index_cutoff_objects})
file(CONFIGURE OUTPUT "${INDEX_CUTOFF_BASE}.json" CONTENT "{\n${index_cutoff_json}\n}\n" @ONLY)
add_custom_command(
  DEPENDS json2cpp "${INDEX_CUTOFF_BASE}.json"
  OUTPUT "${INDEX_CUTOFF_BASE}_impl.hpp" "${INDEX_CUTOFF_BASE}.hpp" "${INDEX_CUTOFF_BASE}.cpp"
  COMMAND json2cpp index_cutoff "${INDEX_CUTOFF_BASE}.json" "${INDEX_CUTOFF_BASE}"
  VERBATIM)

# Linked public-API regression: compiles the generated .cpp files (out-of-line get())
# and includes layouts_impl.hpp for constant-evaluation checks.
add_executable(
  api_regression_tests
  api_regression_tests.cpp
  "${LAYOUTS_BASE_NAME}.cpp"
  "${LAYOUTS_BASE_NAME}.hpp"
  "${LAYOUTS_BASE_NAME}_impl.hpp"
  "${LARGE_ROOT_BASE}.cpp"
  "${LARGE_ROOT_BASE}.hpp"
  "${LARGE_ROOT_BASE}_impl.hpp"
  "${INDEX_CUTOFF_BASE}.cpp"
  "${INDEX_CUTOFF_BASE}.hpp"
  "${INDEX_CUTOFF_BASE}_impl.hpp"
  "${VALUE_INDEX_BASE}.cpp"
  "${VALUE_INDEX_BASE}.hpp"
  "${VALUE_INDEX_BASE}_impl.hpp")
target_link_libraries(api_regression_tests PRIVATE json2cpp_options json2cpp_warnings Catch2::Catch2WithMain)
target_include_directories(api_regression_tests PRIVATE "${CMAKE_SOURCE_DIR}/include")
target_include_directories(api_regression_tests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

catch_discover_tests(api_regression_tests TEST_PREFIX "api_regression.")

# Charset-independent string literals: one ASCII-only fixture, checked at compile time as
# char (UTF-8) and again as char16_t (JSON2CPP_USE_UTF16).
set(UNICODE_BASE_NAME "${CMAKE_CURRENT_BINARY_DIR}/unicode_strings")
file(CONFIGURE OUTPUT "${UNICODE_BASE_NAME}.json" CONTENT [=[
{
  "caf\u00e9": "na\u00efve",
  "bmp": "\u00e9\u4e2d",
  "astral": "\ud83d\ude00",
  "nul": "a\u0000b",
  "digit": "\u00e91",
  "long": "long \u00e9\u4e2d\ud83d\ude00 7",
  "long_nul": "pool\u0000\u00e97 tail",
  "repeat": ["na\u00efve", "\u00e91", "\u00fcber \u00e9t\u00e9", "\u00fcber \u00e9t\u00e9"]
}
]=] @ONLY)
add_custom_command(
  DEPENDS json2cpp "${UNICODE_BASE_NAME}.json"
  OUTPUT "${UNICODE_BASE_NAME}_impl.hpp" "${UNICODE_BASE_NAME}.hpp" "${UNICODE_BASE_NAME}.cpp"
  COMMAND json2cpp unicode_strings "${UNICODE_BASE_NAME}.json" "${UNICODE_BASE_NAME}"
  VERBATIM)

# Exercise multiple compact blocks without checking a large catalogue into the repository.
set(POOLED_BASE_NAME "${CMAKE_CURRENT_BINARY_DIR}/pooled_strings")
string(REPEAT "\\u00e9" 256 pooled_suffix)
set(pooled_input [=[["\u4e2d\u6587\u4eba", "0123456789\u00007\u007f??=\\\"\ud83d\ude00", "question9?", "?=answer99"]=])
foreach(i RANGE 0 79)
  string(APPEND pooled_input ",\"${i}-${pooled_suffix}\"")
endforeach()
string(REPEAT "x" 2050 oversized_literal)
string(APPEND pooled_input ",\"${oversized_literal}\"]\n")
file(CONFIGURE OUTPUT "${POOLED_BASE_NAME}.json" CONTENT "${pooled_input}" @ONLY)
add_custom_command(
  DEPENDS json2cpp "${POOLED_BASE_NAME}.json"
  OUTPUT "${POOLED_BASE_NAME}_impl.hpp" "${POOLED_BASE_NAME}.hpp" "${POOLED_BASE_NAME}.cpp"
  COMMAND json2cpp pooled_strings "${POOLED_BASE_NAME}.json" "${POOLED_BASE_NAME}"
  VERBATIM)

# ASCII-only strings take the compact pool, which stores no second (UTF-16) offset.
set(ASCII_POOL_BASE "${CMAKE_CURRENT_BINARY_DIR}/pooled_ascii")
set(ascii_pool_members)
foreach(i RANGE 39)
  list(APPEND ascii_pool_members "\"ascii-item-${i}\"")
endforeach()
string(JOIN "," ascii_pool_json ${ascii_pool_members})
file(CONFIGURE OUTPUT "${ASCII_POOL_BASE}.json" CONTENT "[${ascii_pool_json}]\n" @ONLY)
add_custom_command(
  DEPENDS json2cpp "${ASCII_POOL_BASE}.json"
  OUTPUT "${ASCII_POOL_BASE}_impl.hpp" "${ASCII_POOL_BASE}.hpp" "${ASCII_POOL_BASE}.cpp"
  COMMAND json2cpp pooled_ascii "${ASCII_POOL_BASE}.json" "${ASCII_POOL_BASE}"
  VERBATIM)

# A document whose root is a single short non-ASCII string.
set(SHORT_ROOT_BASE "${CMAKE_CURRENT_BINARY_DIR}/short_root")
file(CONFIGURE OUTPUT "${SHORT_ROOT_BASE}.json" CONTENT "\"caf\\u00e9\"\n" @ONLY)
add_custom_command(
  DEPENDS json2cpp "${SHORT_ROOT_BASE}.json"
  OUTPUT "${SHORT_ROOT_BASE}_impl.hpp" "${SHORT_ROOT_BASE}.hpp" "${SHORT_ROOT_BASE}.cpp"
  COMMAND json2cpp short_root "${SHORT_ROOT_BASE}.json" "${SHORT_ROOT_BASE}"
  VERBATIM)

foreach(unicode_target IN ITEMS unicode_tests unicode_utf16_tests)
  add_executable(${unicode_target} unicode_tests.cpp "${UNICODE_BASE_NAME}_impl.hpp" "${POOLED_BASE_NAME}_impl.hpp"
                                   "${ASCII_POOL_BASE}_impl.hpp" "${SHORT_ROOT_BASE}_impl.hpp")
  target_link_libraries(${unicode_target} PRIVATE json2cpp_options json2cpp_warnings Catch2::Catch2WithMain)
  target_include_directories(${unicode_target} PRIVATE "${CMAKE_SOURCE_DIR}/include")
  target_include_directories(${unicode_target} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
  if(WIN32 AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(${unicode_target} PRIVATE -fexec-charset=CP1252)
  endif()
  catch_discover_tests(${unicode_target} TEST_PREFIX "${unicode_target}.")
endforeach()
target_compile_definitions(unicode_utf16_tests PRIVATE JSON2CPP_USE_UTF16)

# Generator unit tests: link json2cpp.cpp directly to call compile() with arbitrary documents.
add_executable(generator_tests generator_tests.cpp "${CMAKE_SOURCE_DIR}/src/json2cpp.cpp")
target_include_directories(generator_tests PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(generator_tests PRIVATE json2cpp_options json2cpp_warnings Catch2::Catch2WithMain)
target_link_system_libraries(generator_tests PRIVATE nlohmann_json::nlohmann_json)
catch_discover_tests(generator_tests TEST_PREFIX "generator.")

if(json2cpp_ENABLE_LARGE_TESTS)
  set(BASE_NAME "${CMAKE_CURRENT_BINARY_DIR}/schema")
  add_custom_command(
    DEPENDS json2cpp
    OUTPUT "${BASE_NAME}_impl.hpp" "${BASE_NAME}.hpp" "${BASE_NAME}.cpp"
    COMMAND json2cpp "schema" "${CMAKE_SOURCE_DIR}/examples/Energy+.schema.epJSON" "${BASE_NAME}"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

  # Add a file containing a set of constexpr_schema tests
  add_executable(constexpr_schema_tests constexpr_schema_tests.cpp "${BASE_NAME}_impl.hpp")
  target_link_libraries(constexpr_schema_tests PRIVATE json2cpp_options json2cpp_warnings Catch2::Catch2WithMain)
  target_include_directories(constexpr_schema_tests PRIVATE "${CMAKE_SOURCE_DIR}/include")
  target_include_directories(constexpr_schema_tests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

  if(MSVC)
    target_compile_options(constexpr_schema_tests PRIVATE "/bigobj")
  endif()

  # disable analysis for these very large generated bits of code
  set_target_properties(constexpr_schema_tests PROPERTIES CXX_CPPCHECK "" CXX_CLANG_TIDY "")

  catch_discover_tests(
    constexpr_schema_tests
    TEST_PREFIX
    "constexpr_schema."
    REPORTER
    XML
    OUTPUT_DIR
    .
    OUTPUT_PREFIX
    "constexpr_schema."
    OUTPUT_SUFFIX
    .xml)

  # Disable the constexpr_schema portion of the test, and build again this allows us to have an executable that we can debug when
  # things go wrong with the constexpr_schema testing
  add_executable(relaxed_constexpr_schema_tests constexpr_schema_tests.cpp "${BASE_NAME}_impl.hpp")
  target_link_libraries(relaxed_constexpr_schema_tests PRIVATE json2cpp_options json2cpp_warnings Catch2::Catch2WithMain)
  target_compile_definitions(relaxed_constexpr_schema_tests PRIVATE -DCATCH_CONFIG_RUNTIME_STATIC_REQUIRE)
  target_include_directories(relaxed_constexpr_schema_tests PRIVATE "${CMAKE_SOURCE_DIR}/include")
  target_include_directories(relaxed_constexpr_schema_tests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

  if(MSVC)
    target_compile_options(relaxed_constexpr_schema_tests PRIVATE "/bigobj")
  endif()

  # disable analysis for these very large generated bits of code
  set_target_properties(relaxed_constexpr_schema_tests PROPERTIES CXX_CPPCHECK "" CXX_CLANG_TIDY "")

  catch_discover_tests(
    relaxed_constexpr_schema_tests
    TEST_PREFIX
    "relaxed_constexpr_schema."
    REPORTER
    XML 
    OUTPUT_DIR
    .
    OUTPUT_PREFIX
    "relaxed_constexpr_schema."
    OUTPUT_SUFFIX
    .xml)

endif()
