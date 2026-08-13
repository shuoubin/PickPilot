file(GLOB PROTO_FILES "protos/*.proto")
add_library(proto_common ${PROTO_FILES})
target_include_directories(proto_common PUBLIC ${CMAKE_BINARY_DIR})
target_link_libraries(proto_common PUBLIC protobuf::libprotobuf)

protobuf_generate(TARGET proto_common
    IMPORT_DIRS ${CMAKE_SOURCE_DIR}/protos
)

include_directories(${CMAKE_BINARY_DIR})
link_libraries(proto_common)
