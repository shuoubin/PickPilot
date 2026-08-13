set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/bin)

add_executable(AgentNode
    src/main.cpp
)

target_include_directories(AgentNode PRIVATE
    ${CMAKE_SOURCE_DIR}/common
    ${CMAKE_SOURCE_DIR}/third_party/crow
    ${CMAKE_BINARY_DIR}
    ${Protobuf_INCLUDE_DIRS}
    ${LIBMONGOCXX_INCLUDE_DIRS}
)

target_link_directories(AgentNode PRIVATE
    ${LIBMONGOCXX_LIBRARY_DIRS}
)

target_link_libraries(AgentNode PRIVATE
    proto_common
    curl
    ${gRPC_LIBRARIES}
    ${Protobuf_LIBRARIES}
    ${LIBMONGOCXX_LIBRARIES}
    absl::check
    absl::flags
    absl::flags_parse
    absl::log
    absl::log_initialize
)

target_compile_options(AgentNode PRIVATE
    ${LIBMONGOCXX_CFLAGS_OTHER}
)

target_precompile_headers(AgentNode PRIVATE src/pch.hpp)
