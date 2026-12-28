cmake_minimum_required(VERSION 3.21)
project(ropewalk VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()
if(MSVC)
  add_compile_options(/utf-8)
endif()

add_library(ropewalk
  ropewalk/change.cc ropewalk/document.cc
  ropewalk/internal/bytes.cc ropewalk/internal/checksum.cc ropewalk/internal/history.cc
  ropewalk/internal/merger.cc ropewalk/internal/pieces.cc ropewalk/internal/squeeze.cc
  ropewalk/internal/tags.cc ropewalk/internal/text.cc ropewalk/internal/undo.cc
  ropewalk/internal/utf8.cc ropewalk/internal/walker.cc)
target_include_directories(ropewalk PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(ropewalk PUBLIC cxx_std_20)  # The headers need it too.

if(PROJECT_IS_TOP_LEVEL)
  if(MSVC)
    set(warnings /W4 /WX)
  else()
    set(warnings -Wall -Wextra -Werror)
  endif()
  if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    # GCC 15 gets this one wrong for structs with strings in them.
    list(APPEND warnings -Wno-maybe-uninitialized)
  endif()
  target_compile_options(ropewalk PRIVATE ${warnings})

  enable_testing()
  foreach(test editing_test forgetting_test formatting_test recorded_test refusing_test
          squeezing_test tracking_test undo_test)
    add_executable(${test} tests/${test}.cc tests/testing.cc)
    target_link_libraries(${test} PRIVATE ropewalk)
    target_compile_options(${test} PRIVATE ${warnings})
    add_test(NAME ${test} COMMAND ${test} WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
  endforeach()

  add_executable(speed tests/speed.cc)
  target_link_libraries(speed PRIVATE ropewalk)
  target_compile_options(speed PRIVATE ${warnings})
endif()
