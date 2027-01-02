set(CMAKE_FOLDER "kuap-tests")

function(kuap_add_assert_test name)
  add_executable(${name} ${ARGN})
  target_link_libraries(${name} PRIVATE kuap::kuap)
  target_compile_options(${name} PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall>
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wextra>
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wpedantic>
    $<$<CXX_COMPILER_ID:GNU,Clang>:-UNDEBUG>
  )
  add_test(NAME ${name} COMMAND ${name})
endfunction()

kuap_add_assert_test(buffer_test buffer_test.cpp)
kuap_add_assert_test(frame_test frame_test.cpp)
kuap_add_assert_test(stream_test stream_test.cpp)
kuap_add_assert_test(connection_test net/connection_test.cpp)
kuap_add_assert_test(eventloop_test net/eventloop_test.cpp)
kuap_add_assert_test(server_test net/server_test.cpp)

if(NOT "$ENV{KEUNLAS_LOCALHOST_CRT}" STREQUAL ""
  AND NOT "$ENV{KEUNLAS_LOCALHOST_KEY}" STREQUAL ""
  AND NOT "$ENV{KEUNLAS_CA}" STREQUAL ""
  AND NOT "$ENV{KEUNLAS_CLIENT_CRT}" STREQUAL ""
  AND NOT "$ENV{KEUNLAS_CLIENT_KEY}" STREQUAL "")
  kuap_add_assert_test(tls_server_test net/tls_server_test.cpp)
  set_tests_properties(tls_server_test PROPERTIES LABELS tls)
endif()
