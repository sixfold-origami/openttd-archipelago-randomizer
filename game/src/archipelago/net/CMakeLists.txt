# The Archipelago client stack (apclientpp, wswrap, websocketpp, asio) does not compile as C++20,
# so it is built as its own C++17 library that exposes only standard types to the game.
find_package(OpenSSL REQUIRED)

add_library(ap_net STATIC
    ap_net.cpp
    ap_net.h
)
set_target_properties(ap_net PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES)
target_include_directories(ap_net SYSTEM PRIVATE
    ${CMAKE_SOURCE_DIR}/src/3rdparty
    ${CMAKE_SOURCE_DIR}/src/3rdparty/apclientpp
    ${CMAKE_SOURCE_DIR}/src/3rdparty/wswrap/include
    ${CMAKE_SOURCE_DIR}/src/3rdparty/websocketpp
    ${CMAKE_SOURCE_DIR}/src/3rdparty/asio/include
)
target_compile_definitions(ap_net PRIVATE ASIO_STANDALONE AP_NO_SCHEMA _WEBSOCKETPP_CPP11_STL_)
target_link_libraries(ap_net PRIVATE OpenSSL::SSL OpenSSL::Crypto Threads::Threads)
if(ZLIB_FOUND)
    target_link_libraries(ap_net PRIVATE ZLIB::ZLIB)
else()
    target_compile_definitions(ap_net PRIVATE WSWRAP_NO_COMPRESSION)
endif()
if(MSVC)
    # Use the same C runtime as the game, which switches to the static one for static vcpkg triplets.
    get_target_property(AP_GAME_MSVC_RUNTIME openttd_lib MSVC_RUNTIME_LIBRARY)
    if(AP_GAME_MSVC_RUNTIME)
        set_property(TARGET ap_net PROPERTY MSVC_RUNTIME_LIBRARY "${AP_GAME_MSVC_RUNTIME}")
    endif()
endif()
if(WIN32)
    target_link_libraries(ap_net PRIVATE ws2_32 mswsock crypt32)
    target_compile_definitions(ap_net PRIVATE _WIN32_WINNT=0x0601)
endif()
if(NOT MSVC)
    # The vendored headers are old and noisy; their warnings are not ours to fix.
    target_compile_options(ap_net PRIVATE -w)
endif()

target_link_libraries(openttd_lib ap_net)
