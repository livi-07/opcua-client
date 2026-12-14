cmake_minimum_required(VERSION 3.21)

project(OpcUaClient LANGUAGES C CXX)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(OPEN62541_DIR "D:/work/third_party/open62541")

add_executable(OpcUaClient
    main.cpp
    ${OPEN62541_DIR}/open62541.c
)

target_include_directories(OpcUaClient PRIVATE ${OPEN62541_DIR})
# open62541 在 Windows 上还会枚举网卡：
# socket API 来自 ws2_32，GetAdaptersAddresses 来自 iphlpapi。
target_link_libraries(OpcUaClient PRIVATE ws2_32 iphlpapi)

if(MSVC)
    target_compile_options(OpcUaClient PRIVATE /utf-8 /bigobj)
endif()
