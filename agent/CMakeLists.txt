set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/bin)

add_executable(AgentNode
    src/main.cpp
    src/data_cleaner.cpp
    src/system/system_usage.cpp
    src/vip/vip_state.cpp
    src/vip/vip_takeover.cpp
    src/necessi/necessi_deploy.cpp
    src/mqtt/mqtt_publisher.cpp
    src/docker/docker_client.cpp
    src/docker/container_util.cpp
    src/docker/container_request_builder.cpp
    src/update/agent_update.cpp
    src/command/keepalived_config.cpp
    src/command/command_handler.cpp
    src/command/workstation_param_util.cpp
    src/db/workstation_dao.cpp
)

# paho-mqtt-cpp 依赖 paho-mqtt C 异步库，as-needed 链接需显式带上
find_library(PAHO_MQTT_CPP_LIB paho-mqttpp3 REQUIRED)
find_library(PAHO_MQTT_C_LIB paho-mqtt3as REQUIRED)

target_include_directories(AgentNode PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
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
    ${Protobuf_LIBRARIES}
    ${LIBMONGOCXX_LIBRARIES}
    ${PAHO_MQTT_CPP_LIB}
    ${PAHO_MQTT_C_LIB}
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
