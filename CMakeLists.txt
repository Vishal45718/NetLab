cmake_minimum_required(VERSION 3.16)
project(NetLab VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
add_compile_definitions(_GNU_SOURCE)  # accept4, pipe2
add_compile_options(-Wall -Wextra -Wpedantic -Wshadow)

option(NETLAB_SANITIZE "Build with AddressSanitizer and UBSan" OFF)
if(NETLAB_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -g)
  add_link_options(-fsanitize=address,undefined)
endif()

add_library(netlab_core core/src/socket.cpp core/src/logger.cpp core/src/line_buffer.cpp)
target_include_directories(netlab_core PUBLIC core/include)

add_library(netlab_chat protocols/chat/protocol.cpp apps/tcp/chat_server.cpp)
target_include_directories(netlab_chat PUBLIC protocols/chat apps/tcp)
target_link_libraries(netlab_chat PUBLIC netlab_core)

add_library(netlab_udp apps/udp/udp_chat_server.cpp)
target_include_directories(netlab_udp PUBLIC apps/udp)
target_link_libraries(netlab_udp PUBLIC netlab_core)

add_library(netlab_http protocols/http/http_parser.cpp protocols/http/http_response.cpp apps/http/http_server.cpp)
target_include_directories(netlab_http PUBLIC protocols/http apps/http)
target_link_libraries(netlab_http PUBLIC netlab_core)

add_library(netlab_dns protocols/dns/dns_packet.cpp apps/dns/dns_resolver.cpp)
target_include_directories(netlab_dns PUBLIC protocols/dns apps/dns)
target_link_libraries(netlab_dns PUBLIC netlab_core)

add_library(netlab_diag protocols/diag/subnet.cpp apps/diag/icmp_diag.cpp)
target_include_directories(netlab_diag PUBLIC protocols/diag apps/diag)
target_link_libraries(netlab_diag PUBLIC netlab_core)

add_library(netlab_rftp protocols/rftp/rftp_packet.cpp protocols/rftp/rftp_transfer.cpp)
target_include_directories(netlab_rftp PUBLIC protocols/rftp)
target_link_libraries(netlab_rftp PUBLIC netlab_core)

add_library(netlab_proxy apps/proxy/reverse_proxy.cpp)
target_include_directories(netlab_proxy PUBLIC apps/proxy)
target_link_libraries(netlab_proxy PUBLIC netlab_http)

add_executable(netlab-chat-server apps/tcp/server_main.cpp)
target_link_libraries(netlab-chat-server PRIVATE netlab_chat)
add_executable(netlab-chat-client apps/tcp/client_main.cpp)
target_link_libraries(netlab-chat-client PRIVATE netlab_core)
add_executable(netlab-tcp-echo-server apps/tcp/tcp_echo_server_main.cpp)
target_link_libraries(netlab-tcp-echo-server PRIVATE netlab_core)

add_executable(netlab-udp-echo-server apps/udp/udp_echo_server_main.cpp)
target_link_libraries(netlab-udp-echo-server PRIVATE netlab_core)
add_executable(netlab-udp-echo-client apps/udp/udp_echo_client_main.cpp)
target_link_libraries(netlab-udp-echo-client PRIVATE netlab_core)

add_executable(netlab-udp-chat-server apps/udp/udp_chat_server_main.cpp)
target_link_libraries(netlab-udp-chat-server PRIVATE netlab_udp)
add_executable(netlab-udp-chat-client apps/udp/udp_chat_client_main.cpp)
target_link_libraries(netlab-udp-chat-client PRIVATE netlab_core)

add_executable(netlab-http-server apps/http/http_server_main.cpp)
target_link_libraries(netlab-http-server PRIVATE netlab_http)

add_executable(netlab-dns apps/dns/dns_main.cpp)
target_link_libraries(netlab-dns PRIVATE netlab_dns)

add_executable(netlab apps/diag/netlab_main.cpp)
target_link_libraries(netlab PRIVATE netlab_diag)

add_executable(netlab-reverse-proxy apps/proxy/reverse_proxy_main.cpp)
target_link_libraries(netlab-reverse-proxy PRIVATE netlab_proxy)

include(CTest)
if(BUILD_TESTING)
  find_package(GTest)
  if(GTest_FOUND)
    add_executable(unit_tests tests/unit/test_core.cpp)
    target_link_libraries(unit_tests PRIVATE netlab_chat netlab_udp netlab_http netlab_dns netlab_diag netlab_rftp netlab_proxy GTest::gtest_main)
    add_test(NAME unit COMMAND unit_tests)
  else()
    message(WARNING "GoogleTest not found: unit tests are skipped")
  endif()
  find_package(Python3 COMPONENTS Interpreter)
  if(Python3_FOUND)
    add_test(NAME integration COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_SOURCE_DIR}/tests/integration/test_chat.py -v)
    set_tests_properties(integration PROPERTIES TIMEOUT 120 ENVIRONMENT
      "NETLAB_BIN=${CMAKE_BINARY_DIR}")
    add_test(NAME integration_udp COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_SOURCE_DIR}/tests/integration/test_udp.py -v)
    set_tests_properties(integration_udp PROPERTIES TIMEOUT 60 ENVIRONMENT
      "NETLAB_BIN=${CMAKE_BINARY_DIR}")
    add_test(NAME integration_http COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_SOURCE_DIR}/tests/integration/test_http.py -v)
    set_tests_properties(integration_http PROPERTIES TIMEOUT 60 ENVIRONMENT
      "NETLAB_BIN=${CMAKE_BINARY_DIR}")
    add_test(NAME integration_proxy COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_SOURCE_DIR}/tests/integration/test_proxy.py -v)
    set_tests_properties(integration_proxy PROPERTIES TIMEOUT 60 ENVIRONMENT
      "NETLAB_BIN=${CMAKE_BINARY_DIR}")
  endif()
endif()
