build_lib(
  LIBNAME ethernet
  SOURCE_FILES
    helper/ethernet-helper.cc
    model/ethernet-backoff.cc
    model/ethernet-channel.cc
    model/ethernet-net-device.cc
  HEADER_FILES
    helper/ethernet-helper.h
    model/ethernet-backoff.h
    model/ethernet-channel.h
    model/ethernet-net-device.h
  LIBRARIES_TO_LINK
    ${libnetwork}
    ${libinternet}
  TEST_SOURCES test/ethernet-test-suite.cc
)

set(BLIB_LIBNAME ethernet)
build_lib_example(
  NAME ethernet-example
  SOURCE_FILES example/ethernet-example.cc
  LIBRARIES_TO_LINK
    ${libethernet}
    ${libapplications}
    ${libinternet}
)
