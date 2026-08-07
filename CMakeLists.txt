cmake_minimum_required(VERSION 3.16)
project(RobotManager C CXX)

set(GREENSSER_VERSION "dev" CACHE STRING "Greenseer version string")
add_compile_definitions(GREENSSER_VERSION="${GREENSSER_VERSION}")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# 设置生成 compile_commands.json
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# 设置 RPATH，让可执行文件记住库路径
set(CMAKE_BUILD_WITH_INSTALL_RPATH TRUE)
set(CMAKE_INSTALL_RPATH_USE_LINK_PATH TRUE)

if(EXISTS "/usr/local/mongocxx/lib")
    set(CMAKE_INSTALL_RPATH "/usr/local/mongocxx/lib")
endif()
set(BUILD_SHARED_LIBS OFF)

find_package(PkgConfig REQUIRED)

# 通过 pkg-config 查找 libmongocxx
pkg_check_modules(LIBMONGOCXX REQUIRED libmongocxx)

include(cmake/common.cmake)
include_directories(/usr/local/grpc/include)

include(cmake/protos.cmake)

add_subdirectory(agent)
add_subdirectory(backend)