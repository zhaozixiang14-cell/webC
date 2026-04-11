cmake_minimum_required(VERSION 3.15)

project(test)

# ==============================================
# 1. 🔧 先定义选项（必须在 add_executable 之前）
# ==============================================
option(ENABLE_HTTP2 "Enable HTTP/2 protocol support" ON)

include_directories(${HEAD_PATH})
include_directories(${HEAD_PATH_MIDDLEWARES})

find_package(OpenSSL REQUIRED)
find_package(spdlog REQUIRED)

set(EXECUTABLE_OUTPUT_PATH PROJECT_BINARY_DIR/bin)

# add_executable(test1 test1.cpp)
# add_executable(test2 test2.cpp)
# add_executable(test3 test3.cpp)

# add_executable(test4 test4.cpp)

add_executable(test5 test5.cpp 
    ../src/Hpack.cpp 
    ../src/Http2Frame.cpp 
    ../src/Http2Stream.cpp 
    ../src/Logger.cpp 
    ../src/WorkPool.cpp 
    ../src/App.cpp 
    ../src/Route.cpp 
    ../src/Session.cpp
    ../src/Parse.cpp
    ../src/Request.cpp
    ../src/Response.cpp
    ../src/util.cpp
    ../src/ProtocolHandler.cpp
    ../src/http1/Http1Handler.cpp
    ../src/http2/Http2Handler.cpp
    ../src/websocket/WebSocketHandler.cpp)

target_link_libraries(test5 OpenSSL::SSL OpenSSL::Crypto spdlog::spdlog)

# ==============================================
# 5. ✅ 根据选项传递宏定义（必须在 add_executable 之后）
# ==============================================
if(ENABLE_HTTP2)
    # 注意：这里的 my_server 必须和上面 add_executable 的名字完全一致！
    target_compile_definitions(test5 PRIVATE ENABLE_HTTP2=1)
    message(STATUS "✅ HTTP/2 support: ENABLED")
else()
    message(STATUS "❌ HTTP/2 support: DISABLED (HTTP/1.1 only)")
endif()

