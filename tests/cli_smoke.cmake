# CLI smoke test runner (see modconductor_add_cli_smoke in tests/CMakeLists.txt):
#   cmake -DEXE=<modconductor> -DARGS=a|b -DEXPECT_CODE=<n> -DEXPECT_REGEX=<re>
#         [-DEMPTY_DIR=TRUE] -DWORK_DIR=<dir> -P cli_smoke.cmake
#
# Fails unless the exit code equals EXPECT_CODE and stdout+stderr match
# EXPECT_REGEX.

if(NOT EXE OR NOT WORK_DIR OR NOT DEFINED EXPECT_CODE)
    message(FATAL_ERROR "cli_smoke: EXE, WORK_DIR and EXPECT_CODE are required")
endif()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/config")
# Keep the user's settings out of it.
set(ENV{XDG_CONFIG_HOME} "${WORK_DIR}/config")

string(REPLACE "|" ";" _args "${ARGS}")
if(EMPTY_DIR)
    file(MAKE_DIRECTORY "${WORK_DIR}/empty")
    list(APPEND _args "${WORK_DIR}/empty")
endif()

execute_process(
    COMMAND "${EXE}" ${_args}
    RESULT_VARIABLE _code
    OUTPUT_VARIABLE _out
    ERROR_VARIABLE _out
    TIMEOUT 30)

message(STATUS "exit code: ${_code}\noutput:\n${_out}")
if(NOT "${_code}" STREQUAL "${EXPECT_CODE}")
    message(FATAL_ERROR "cli_smoke: expected exit code ${EXPECT_CODE}, got ${_code}")
endif()
if(DEFINED EXPECT_REGEX AND NOT EXPECT_REGEX STREQUAL "")
    if(NOT _out MATCHES "${EXPECT_REGEX}")
        message(FATAL_ERROR "cli_smoke: output does not match '${EXPECT_REGEX}'")
    endif()
endif()
file(REMOVE_RECURSE "${WORK_DIR}")
