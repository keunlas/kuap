cmake_minimum_required(VERSION 3.23)

project(kuap VERSION 1.0.0 LANGUAGES CXX)

# Build Options
option(BUILD_TESTING "Build tests" OFF)
option(BUILD_EXAMPLES "Build examples" OFF)
option(BUILD_SHARED_LIBS "Build shared libraries" OFF)

# CMake Tools
include(CTest) # for ctest
include(GNUInstallDirs) # for install
include(CMakePackageConfigHelpers) # for install

# Dependencies
find_package(PkgConfig REQUIRED)
pkg_check_modules(ASIO REQUIRED IMPORTED_TARGET asio)
pkg_check_modules(OPENSSL REQUIRED IMPORTED_TARGET openssl)
pkg_check_modules(URING REQUIRED IMPORTED_TARGET liburing)

# Project Target
add_library(kuap
  ${CMAKE_CURRENT_SOURCE_DIR}/src/kuap/buffer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/kuap/frame.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/kuap/stream.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/kuap/net/eventloop.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/kuap/net/transport.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/kuap/net/connection.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/kuap/net/server.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/kuap/net/tls/transport.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/kuap/net/tls/server.cpp
)
target_sources(kuap PUBLIC
  FILE_SET HEADERS BASE_DIRS include FILES
  ${CMAKE_CURRENT_SOURCE_DIR}/include/kuap/kuap.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/kuap/buffer.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/kuap/frame.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/kuap/stream.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/kuap/net/eventloop.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/kuap/net/transport.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/kuap/net/connection.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/kuap/net/server.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/kuap/net/tls/transport.h
  ${CMAKE_CURRENT_SOURCE_DIR}/include/kuap/net/tls/server.h
)

# Project Target Settings
add_library(kuap::kuap ALIAS kuap)
target_compile_options(kuap PRIVATE -Wall -Wextra -Wpedantic)
target_compile_features(kuap PUBLIC cxx_std_23)
target_link_libraries(kuap PUBLIC PkgConfig::OPENSSL)
target_link_libraries(kuap PUBLIC PkgConfig::ASIO)
target_link_libraries(kuap PUBLIC PkgConfig::URING)
target_compile_definitions(kuap PUBLIC ASIO_HAS_IO_URING)
set_target_properties(kuap PROPERTIES
  VERSION ${PROJECT_VERSION}
  SOVERSION ${PROJECT_VERSION_MAJOR}
  FOLDER "kuap-libs"
)

# Build tests
if(BUILD_TESTING)
  add_subdirectory(test)
endif()

# Build examples
if(BUILD_EXAMPLES)
  add_subdirectory(example)
endif()

# Install Config
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/kuap-install.cmake)
