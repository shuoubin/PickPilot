set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/bin)
# 添加服务器可执行文件
add_executable(AgentNode src/main.cpp)
target_include_directories(AgentNode PRIVATE ${CMAKE_BINARY_DIR}/protos)
target_link_libraries(AgentNode PRIVATE
    absl::check
    absl::flags
    absl::flags_parse
    absl::log
    absl::log_initialize
    ${gRPC_LIBRARIES}
    ${Protobuf_LIBRARIES}
)