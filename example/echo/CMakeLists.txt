add_executable(echo_s echo_s.cpp)
target_link_libraries(echo_s PRIVATE kuap::kuap)
target_compile_options(echo_s PRIVATE -Wall -Wextra -Wpedantic)

add_executable(echo_c echo_c.cpp)
target_link_libraries(echo_c PRIVATE kuap::kuap)
target_compile_options(echo_c PRIVATE -Wall -Wextra -Wpedantic)
