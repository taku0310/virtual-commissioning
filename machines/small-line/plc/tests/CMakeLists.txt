# 試験用PLCプログラムの単体テスト。代役PLCの本体（softplc）にも組み込み、つながることを確かめる。
#   cmake -S machines/small-line/plc/tests -B build/small-line
cmake_minimum_required(VERSION 3.18)
project(small_line_tests LANGUAGES C)
enable_testing()

get_filename_component(PLC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
get_filename_component(SOFTPLC_DIR "${PLC_DIR}/../../../parts/soft-program-app" ABSOLUTE)

set(SOFTPLC_PROGRAM_DIR "${PLC_DIR}" CACHE PATH "" FORCE)
set(SOFTPLC_WERROR ON CACHE BOOL "" FORCE)
set(SOFTPLC_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${SOFTPLC_DIR}" softplc)

function(small_line_test name)
  add_executable(${name} ${name}.c "${PLC_DIR}/line.c" ${ARGN})
  target_include_directories(${name} PRIVATE "${PLC_DIR}" "${SOFTPLC_DIR}/tests")
  target_link_libraries(${name} PRIVATE softplc_core)
  target_compile_options(${name} PRIVATE -Wall -Wextra -Werror)
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES TIMEOUT 20)
endfunction()

small_line_test(test_line)
small_line_test(test_register "${PLC_DIR}/register.c")
