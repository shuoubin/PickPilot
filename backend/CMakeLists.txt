set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/bin)

find_package(CURL REQUIRED)
find_package(OpenSSL REQUIRED)

add_executable(RobotManager
    src/main.cpp
    src/server.cpp
    src/tunnel_connection.cpp
    src/tunnel_registry.cpp
    src/tunnel_server.cpp
    src/helper/mongodb_helper.cpp
    src/helper/auth_helper.cpp
    src/api/container_api.cpp
    src/api/workstation_api.cpp
    src/api/model_api.cpp
    src/api/server_api.cpp
    src/api/site_api.cpp
    src/api/user_api.cpp
)

target_compile_definitions(RobotManager PRIVATE
    CROW_STATIC_DIRECTORY="./public/"
    CROW_STATIC_ENDPOINT="/public/<path>"
)

target_include_directories(RobotManager PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/common
    ${CMAKE_SOURCE_DIR}/third_party/crow
    ${CMAKE_BINARY_DIR}
    ${Protobuf_INCLUDE_DIRS}
    ${LIBMONGOCXX_INCLUDE_DIRS}
    ${CURL_INCLUDE_DIRS}
)

target_link_directories(RobotManager PRIVATE
    ${LIBMONGOCXX_LIBRARY_DIRS}
)

target_link_libraries(RobotManager PRIVATE
    proto_common
    ${Protobuf_LIBRARIES}
    ${LIBMONGOCXX_LIBRARIES}
    ${CURL_LIBRARIES}
    OpenSSL::SSL
    OpenSSL::Crypto
    ${gRPC_LIBRARIES}
    absl::flags
    absl::flags_parse
    absl::log
    absl::log_initialize
)

target_compile_options(RobotManager PRIVATE
    ${LIBMONGOCXX_CFLAGS_OTHER}
)

target_precompile_headers(RobotManager PRIVATE src/pch.hpp)
