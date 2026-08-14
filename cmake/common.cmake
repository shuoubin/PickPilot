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
# Looks for protobuf-config.cmake installed by our source-built protobuf
# (third_party/protobuf/protobuf-dev.Dockerfile, /usr/local/protobuf).
# MODULE_COMPATIBLE provides the protobuf_generate() function used in
# protos/CMakeLists.txt, and the protobuf::libprotobuf target carries its
# abseil dependencies for static linking.
option(protobuf_MODULE_COMPATIBLE TRUE)
find_package(Protobuf CONFIG REQUIRED)
message(STATUS "Using protobuf ${Protobuf_VERSION}")

# Find Abseil installation
# Looks for abslConfig.cmake file installed by Abseil's cmake installation.
find_package(absl CONFIG REQUIRED)
message(STATUS "Using absl ${absl_VERSION}")
