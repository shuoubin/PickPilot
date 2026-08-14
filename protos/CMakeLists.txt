# proto_common 必须定义在本目录（protos/）下：
# protobuf_generate 会把 -I ${CMAKE_CURRENT_SOURCE_DIR} 排在首位，
# 这样 proto 的规范名与 import 路径一致（均相对 protos 目录），
# 否则同一文件会以两种名字被编译，导致 PROTOBUF_INTERNAL_EXPORT_* 宏名错位。
file(GLOB PROTO_FILES CONFIGURE_DEPENDS "*.proto")

add_library(proto_common ${PROTO_FILES})
target_include_directories(proto_common PUBLIC ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(proto_common PUBLIC protobuf::libprotobuf)

protobuf_generate(TARGET proto_common
    IMPORT_DIRS ${CMAKE_CURRENT_SOURCE_DIR}
)
