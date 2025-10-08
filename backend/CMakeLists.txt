set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/bin)

add_executable(RobotManager
    ./src/main.cpp
)

target_include_directories(RobotManager PRIVATE
    ${CMAKE_SOURCE_DIR}/third_party/crow
)