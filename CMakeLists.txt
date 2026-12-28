cmake_minimum_required(VERSION 3.20)
project(ropewalk CXX)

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
  src/document.cpp src/history.cpp src/pack.cpp src/pieces.cpp src/text.cpp src/walker.cpp)
target_include_directories(ropewalk PUBLIC include PRIVATE src)

if(PROJECT_IS_TOP_LEVEL)
  enable_testing()
  add_executable(ropewalk-tests tests/tests.cpp)
  target_link_libraries(ropewalk-tests PRIVATE ropewalk)
  add_test(NAME ropewalk-tests COMMAND ropewalk-tests WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})

  add_executable(ropewalk-speed tests/speed.cpp)
  target_link_libraries(ropewalk-speed PRIVATE ropewalk)
endif()
