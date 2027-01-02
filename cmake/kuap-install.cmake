# target kuap
install(
  TARGETS kuap EXPORT kuap-targets
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT rt
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT rt NAMELINK_COMPONENT dev
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT dev
  FILE_SET HEADERS DESTINATION ${CMAKE_INSTALL_INCLUDEDIR} COMPONENT dev
)

# lib/cmake/kuap/kuap-targets.cmake
install(
  EXPORT kuap-targets FILE kuap-targets.cmake NAMESPACE kuap::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/kuap COMPONENT dev
)

# lib/cmake/kuap/kuap-config-version.cmake
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/kuap-config-version.cmake
  VERSION "${PROJECT_VERSION}" COMPATIBILITY SameMajorVersion
)
install(
  FILES ${CMAKE_CURRENT_BINARY_DIR}/kuap-config-version.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/kuap COMPONENT dev
)

# lib/cmake/kuap/kuap-config.cmake
configure_package_config_file(
  ${CMAKE_CURRENT_SOURCE_DIR}/cmake/kuap-config.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/kuap-config.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/kuap
)
install(
  FILES ${CMAKE_CURRENT_BINARY_DIR}/kuap-config.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/kuap COMPONENT dev
)

# pkg-config
set(PC_PREFIX "${CMAKE_INSTALL_PREFIX}")
set(PC_LIBDIR "\${prefix}/${CMAKE_INSTALL_LIBDIR}")
set(PC_INCLUDEDIR "\${prefix}/${CMAKE_INSTALL_INCLUDEDIR}")
set(PC_REQUIRES "asio openssl liburing")
configure_file(
  pkgconfig/kuap.pc.in
  ${CMAKE_CURRENT_BINARY_DIR}/kuap.pc
  @ONLY
)
install(
  FILES ${CMAKE_CURRENT_BINARY_DIR}/kuap.pc
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig COMPONENT dev
)
