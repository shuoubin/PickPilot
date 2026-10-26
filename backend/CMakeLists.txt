set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/bin)

find_package(CURL REQUIRED)
find_package(OpenSSL REQUIRED)

add_executable(RobotManager
    src/main.cpp
    src/server.cpp
    src/db/site_dao.cpp
    src/db/user_dao.cpp
    src/db/server_dao.cpp
    src/db/workstation_dao.cpp
    src/db/device_dao.cpp
    src/db/update_version_dao.cpp
    src/db/agent_update_dao.cpp
    src/db/batch_job_dao.cpp
    src/batch/batch_job_executor.cpp
    src/mqtt/mqtt_client.cpp
    src/auth/auth_helper.cpp
    src/http/registry_client.cpp
    src/http/vip_validation.cpp
    src/alarm/alarm_reporter.cpp
    src/alarm/alarm_cards.cpp
    src/alarm/alarm_rules.cpp
    src/alarm/alarm_rules_tick.cpp
    src/api/user_api.cpp
    src/api/site_api.cpp
    src/api/server_api.cpp
    src/api/workstation_api.cpp
    src/api/container_api.cpp
    src/api/batch_api.cpp
    src/api/report_ws_api.cpp
    src/api/device_api.cpp
    src/api/device_auth_api.cpp
    src/util/crypto.cpp
)

# paho-mqtt-cpp 依赖 paho-mqtt C 异步库，as-needed 链接需显式带上
find_library(PAHO_MQTT_CPP_LIB paho-mqttpp3 REQUIRED)
find_library(PAHO_MQTT_C_LIB paho-mqtt3as REQUIRED)

target_compile_definitions(RobotManager PRIVATE
    CROW_STATIC_DIRECTORY="./public/"
    CROW_STATIC_ENDPOINT="/public/<path>"
)

target_include_directories(RobotManager PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/common
    ${CMAKE_SOURCE_DIR}/third_party/crow
    ${CMAKE_SOURCE_DIR}/third_party/jwt-cpp/include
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
    ${PAHO_MQTT_CPP_LIB}
    ${PAHO_MQTT_C_LIB}
    ${CURL_LIBRARIES}
    OpenSSL::SSL
    OpenSSL::Crypto
    absl::flags
    absl::flags_parse
    absl::log
    absl::log_initialize
)

target_compile_options(RobotManager PRIVATE
    ${LIBMONGOCXX_CFLAGS_OTHER}
)

target_precompile_headers(RobotManager PRIVATE src/pch.hpp)
