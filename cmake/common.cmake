# cmake build file for greenseer.
# Assumes protobuf and abseil have been installed using cmake.

cmake_minimum_required(VERSION 3.16)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED True)

if(MSVC)
  add_definitions(-D_WIN32_WINNT=0x600)
endif()

find_package(Threads REQUIRED)

# Find Protobuf installation
# Ubuntu's apt libprotobuf-dev ships no CMake config files (only headers,
# libs and pkg-config), so use CMake's built-in FindProtobuf module instead
# of find_package(Protobuf CONFIG).
find_package(Protobuf REQUIRED)
message(STATUS "Using protobuf ${Protobuf_VERSION}")

# Find Abseil installation
# Looks for abslConfig.cmake file installed by Abseil's cmake installation.
find_package(absl CONFIG REQUIRED)
message(STATUS "Using absl ${absl_VERSION}")
