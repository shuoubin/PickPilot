set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/bin)
# 添加服务器可执行文件
add_executable(AgentNode
    src/main.cpp
    src/docker_client.cpp
    src/tunnel_client.cpp
    src/system_usage.cpp
    src/model_publish_rpc.cpp
    src/data_cleaner.cpp
)

target_include_directories(AgentNode PRIVATE
    ${CMAKE_SOURCE_DIR}/third_party/crow
    ${CMAKE_BINARY_DIR}
    ${Protobuf_INCLUDE_DIRS}
)

target_link_libraries(AgentNode PRIVATE
    proto_common
    curl
    ${gRPC_LIBRARIES}
    ${Protobuf_LIBRARIES}
    ${_REFLECTION}
    absl::check
    absl::flags
    absl::flags_parse
    absl::log
    absl::log_initialize
)
