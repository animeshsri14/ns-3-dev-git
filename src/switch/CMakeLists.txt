## CMakeLists.txt for src/switched-ethernet
##
## Build the switched-ethernet ns-3 module.
##
## This module depends on `network` for the bridge/switch abstractions and
## `ethernet` for the switched Ethernet integration tests and example.

build_lib(
  LIBNAME switched-ethernet
  SOURCE_FILES
    model/mac-learning-table.cc
    model/switch-scheduler.cc
    model/switch-port-queue-manager.cc
    model/switch-net-device.cc
    helper/switch-helper.cc
  HEADER_FILES
    model/mac-learning-table.h
    model/switch-scheduler.h
    model/switch-port-queue-manager.h
    model/switch-net-device.h
    helper/switch-helper.h
  LIBRARIES_TO_LINK
    ${libnetwork}
    ${libbridge}
    ${libethernet}
  TEST_SOURCES
    test/switch-test-suite.cc
)

# ── Examples ──────────────────────────────────────────────────────────────────

set(BLIB_LIBNAME switched-ethernet)
build_lib_example(
  NAME switched-ethernet-queue-comparison
  SOURCE_FILES example/switched-ethernet-queue-comparison.cc
  LIBRARIES_TO_LINK
    ${libswitched-ethernet}
    ${libethernet}
    ${libinternet}
    ${libapplications}
)
