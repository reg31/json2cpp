# Regression for the json2cpp command line: version reporting and exit codes.
#
# 5.6 shipped a placeholder `--version` that fell through into a compile, and returned
# success after compile_to() threw. Every case below must hold for a release build.
#
# Registered with CTest by test/CMakeLists.txt, and runnable against any binary:
#
#   cmake -DJSON2CPP_EXECUTABLE=<path/to/json2cpp> -DJSON2CPP_EXPECTED_VERSION=<major.minor>
#         -DJSON2CPP_VALID_INPUT=<path/to/examples/test.json> -DJSON2CPP_WORK_DIR=<scratch dir>
#         -P test/cli_regression.cmake
#
# JSON2CPP_WORK_DIR is only a parent: each run writes into a fresh, uniquely named
# subdirectory beneath it. Nothing that already exists there is deleted or overwritten,
# so a mistyped path cannot destroy anything. Old run directories are left in place.

cmake_minimum_required(VERSION 3.28)

foreach(required IN ITEMS JSON2CPP_EXECUTABLE JSON2CPP_EXPECTED_VERSION JSON2CPP_VALID_INPUT JSON2CPP_WORK_DIR)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "cli_regression.cmake: ${required} must be set")
  endif()
endforeach()

get_filename_component(JSON2CPP_EXECUTABLE "${JSON2CPP_EXECUTABLE}" ABSOLUTE)
get_filename_component(JSON2CPP_VALID_INPUT "${JSON2CPP_VALID_INPUT}" ABSOLUTE)
get_filename_component(JSON2CPP_WORK_DIR "${JSON2CPP_WORK_DIR}" ABSOLUTE)

if(NOT EXISTS "${JSON2CPP_EXECUTABLE}")
  message(FATAL_ERROR "cli_regression.cmake: no executable at '${JSON2CPP_EXECUTABLE}'")
endif()
if(NOT EXISTS "${JSON2CPP_VALID_INPUT}")
  message(FATAL_ERROR "cli_regression.cmake: no input at '${JSON2CPP_VALID_INPUT}'")
endif()

# Never delete the caller's directory. Pick a run subdirectory that does not exist yet,
# then point JSON2CPP_WORK_DIR at it so every case below writes only inside this run.
set(JSON2CPP_WORK_PARENT "${JSON2CPP_WORK_DIR}")
if(EXISTS "${JSON2CPP_WORK_PARENT}" AND NOT IS_DIRECTORY "${JSON2CPP_WORK_PARENT}")
  message(FATAL_ERROR "cli_regression.cmake: JSON2CPP_WORK_DIR '${JSON2CPP_WORK_PARENT}' is not a directory")
endif()
set(JSON2CPP_WORK_DIR "")
foreach(attempt RANGE 1 16)
  string(RANDOM LENGTH 16 ALPHABET "abcdefghijklmnopqrstuvwxyz0123456789" run_token)
  set(run_candidate "${JSON2CPP_WORK_PARENT}/cli_regression_run_${run_token}")
  if(NOT EXISTS "${run_candidate}")
    set(JSON2CPP_WORK_DIR "${run_candidate}")
    break()
  endif()
endforeach()
if(JSON2CPP_WORK_DIR STREQUAL "")
  message(FATAL_ERROR "cli_regression.cmake: no unused run directory under '${JSON2CPP_WORK_PARENT}'")
endif()
file(MAKE_DIRECTORY "${JSON2CPP_WORK_DIR}")
message(STATUS "json2cpp CLI regression run directory: ${JSON2CPP_WORK_DIR}")

set(failures "")

# Runs json2cpp with the given arguments; sets `exit_code` and `output` (stdout + stderr).
macro(run_json2cpp)
  execute_process(
    COMMAND "${JSON2CPP_EXECUTABLE}" ${ARGN}
    WORKING_DIRECTORY "${JSON2CPP_WORK_DIR}"
    RESULT_VARIABLE exit_code
    OUTPUT_VARIABLE standard_output
    ERROR_VARIABLE standard_error)
  set(output "${standard_output}${standard_error}")
endmacro()

macro(fail case_name reason)
  string(APPEND failures "\n[${case_name}] ${reason}\n  exit code: ${exit_code}\n  output: ${output}")
endmacro()

# A reported failure is exit code 1 from main(); a crash or signal is not acceptable.
macro(expect_reported_failure case_name diagnostic)
  if(NOT exit_code STREQUAL "1")
    fail("${case_name}" "expected exit code 1")
  endif()
  string(FIND "${output}" "${diagnostic}" diagnostic_position)
  if(diagnostic_position EQUAL -1)
    fail("${case_name}" "expected a diagnostic containing '${diagnostic}'")
  endif()
endmacro()

macro(expect_no_outputs case_name base)
  foreach(suffix IN ITEMS ".hpp" ".cpp" "_impl.hpp")
    if(EXISTS "${base}${suffix}")
      fail("${case_name}" "'${base}${suffix}' must not be written")
    endif()
  endforeach()
endmacro()

# --version prints the project version, succeeds, and does not start a compile.
run_json2cpp(--version)
if(NOT exit_code STREQUAL "0")
  fail("version" "expected exit code 0")
endif()
string(STRIP "${output}" version_output)
if(NOT version_output STREQUAL "json2cpp version ${JSON2CPP_EXPECTED_VERSION}")
  fail("version" "expected exactly 'json2cpp version ${JSON2CPP_EXPECTED_VERSION}'")
endif()

# Missing positional arguments are a usage error, not a compile of an empty path.
run_json2cpp()
if(NOT exit_code MATCHES "^[0-9]+$" OR exit_code EQUAL 0)
  fail("no_arguments" "expected a non-zero exit code")
endif()
string(FIND "${output}" "Loading file" loading_position)
if(NOT loading_position EQUAL -1)
  fail("no_arguments" "must not start a compile")
endif()

run_json2cpp(only_a_name)
if(NOT exit_code MATCHES "^[0-9]+$" OR exit_code EQUAL 0)
  fail("one_argument" "expected a non-zero exit code")
endif()

# An input file that does not exist.
set(missing_base "${JSON2CPP_WORK_DIR}/missing_out")
run_json2cpp(cli_doc "${JSON2CPP_WORK_DIR}/does_not_exist.json" "${missing_base}")
expect_reported_failure("missing_input" "Unable to open input file")
expect_no_outputs("missing_input" "${missing_base}")

# Truncated JSON.
set(truncated_base "${JSON2CPP_WORK_DIR}/truncated_out")
file(WRITE "${JSON2CPP_WORK_DIR}/truncated.json" "{\"a\": ")
run_json2cpp(cli_doc "${JSON2CPP_WORK_DIR}/truncated.json" "${truncated_base}")
expect_reported_failure("truncated_input" "parse error")
expect_no_outputs("truncated_input" "${truncated_base}")

# A parse diagnostic names the exact input path and keeps the parser's line and column.
set(located_base "${JSON2CPP_WORK_DIR}/located_out")
file(WRITE "${JSON2CPP_WORK_DIR}/located.json" "{\n  \"a\": 1,\n  \"b\": ]\n}\n")
run_json2cpp(cli_doc "${JSON2CPP_WORK_DIR}/located.json" "${located_base}")
expect_reported_failure("located_parse_error" "Unable to parse input file '${JSON2CPP_WORK_DIR}/located.json'")
expect_reported_failure("located_parse_error" "parse error at line 3, column 8")
string(FIND "${standard_error}" "Unable to parse input file '${JSON2CPP_WORK_DIR}/located.json'" located_error_position)
if(located_error_position EQUAL -1)
  fail("located_parse_error" "expected the filename-bearing diagnostic on stderr")
endif()
expect_no_outputs("located_parse_error" "${located_base}")

# An empty file.
set(empty_base "${JSON2CPP_WORK_DIR}/empty_out")
file(WRITE "${JSON2CPP_WORK_DIR}/empty.json" "")
run_json2cpp(cli_doc "${JSON2CPP_WORK_DIR}/empty.json" "${empty_base}")
expect_reported_failure("empty_input" "parse error")
expect_no_outputs("empty_input" "${empty_base}")

# Content after the first JSON value must be rejected instead of silently dropped.
set(trailing_base "${JSON2CPP_WORK_DIR}/trailing_out")
file(WRITE "${JSON2CPP_WORK_DIR}/trailing.json" "{\"a\": 1}\n{\"b\": 2}\n")
run_json2cpp(cli_doc "${JSON2CPP_WORK_DIR}/trailing.json" "${trailing_base}")
expect_reported_failure("trailing_content" "parse error")
expect_no_outputs("trailing_content" "${trailing_base}")

# An output location that cannot be created: its parent directory is a regular file.
file(WRITE "${JSON2CPP_WORK_DIR}/blocker" "not a directory\n")
run_json2cpp(cli_doc "${JSON2CPP_VALID_INPUT}" "${JSON2CPP_WORK_DIR}/blocker/out")
if(NOT exit_code STREQUAL "1")
  fail("unwritable_output" "expected exit code 1")
endif()

# A valid document succeeds and writes all three files.
set(valid_base "${JSON2CPP_WORK_DIR}/nested/valid_out")
run_json2cpp(cli_doc "${JSON2CPP_VALID_INPUT}" "${valid_base}")
if(NOT exit_code STREQUAL "0")
  fail("valid_input" "expected exit code 0")
endif()
foreach(suffix IN ITEMS ".hpp" ".cpp" "_impl.hpp")
  if(NOT EXISTS "${valid_base}${suffix}")
    fail("valid_input" "'${valid_base}${suffix}' was not written")
  endif()
endforeach()
if(EXISTS "${valid_base}.hpp")
  file(READ "${valid_base}.hpp" valid_header)
  string(FIND "${valid_header}" "namespace compiled_json::cli_doc" namespace_position)
  if(namespace_position EQUAL -1)
    fail("valid_input" "generated header does not declare namespace compiled_json::cli_doc")
  endif()
endif()

if(NOT failures STREQUAL "")
  message(FATAL_ERROR "json2cpp CLI regression failed:${failures}")
endif()
message(STATUS "json2cpp CLI regression passed for version ${JSON2CPP_EXPECTED_VERSION}")
