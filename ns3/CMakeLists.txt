# Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
# SPDX-License-Identifier: GPL-2.0-only
#
# The `beesensor` ns-3 contrib module: BeeSensor's simulator-free core/ (one
# directory up, MIT OR GPL-2.0-only) compiled into ns-3 on swarm-core, with the
# packet codec between ns-3 packets and the core's messages and the adapter on
# SwarmRoutingBase that carries out the core's decisions (model/), a helper,
# an example and the test suite. Install it next to swarm-core:
#
#   ns3-build-contrib --test swarm-core=/src/swarm-adapter-ns3 beesensor=/src/beesensor/ns3
#
# ns-3 reaches this directory through contrib/beesensor, a link to the
# checkout's ns3/: core/ is found beside the link's target, not beside the link.
get_filename_component(beesensor_ns3_dir "${CMAKE_CURRENT_SOURCE_DIR}" REALPATH)
get_filename_component(beesensor_core_dir "${beesensor_ns3_dir}/../core" ABSOLUTE)
# core/ includes swarm-core's primitives without the ns3/ prefix; their
# directory comes with ${libswarm-core}, which links swarm-core's swarm::core
# PUBLIC (swarm-routing/swarm-adapter-ns3#258).
foreach(d "${beesensor_core_dir}" "${PROJECT_SOURCE_DIR}/contrib/swarm-core")
  if(NOT EXISTS "${d}")
    message(FATAL_ERROR "beesensor: ${d} not found (install swarm-core as contrib/swarm-core)")
  endif()
endforeach()
include_directories("${beesensor_core_dir}")
# the core's test list, which the suite runs as ns-3 test cases
include_directories("${beesensor_core_dir}/test")

# core::version() and its test read the package version, .cz.toml's, as
# core/CMakeLists.txt sets it.
set(beesensor_version 0.0.0)
if(EXISTS "${beesensor_core_dir}/../.cz.toml")
  file(STRINGS "${beesensor_core_dir}/../.cz.toml" beesensor_version REGEX "^version = " LIMIT_COUNT 1)
  string(REGEX REPLACE "^version = \"([0-9.]+)\".*" "\\1" beesensor_version "${beesensor_version}")
endif()
add_compile_definitions(BEESENSOR_CORE_VERSION_STRING="${beesensor_version}")

# The harness arm, only where swarm-routing/sim-tools' routing-bench is
# installed and enabled. Its library is named through a variable: ns-3 scans
# module CMakeLists for library tokens, and `beesensor` must also build alone
# (routing-bench README, "Registering an arm").
set(beesensor_bench_sources)
set(beesensor_bench_libs)
set(beesensor_bench_module routing-bench)
if(EXISTS ${PROJECT_SOURCE_DIR}/contrib/${beesensor_bench_module}/CMakeLists.txt
   AND beesensor_bench_module IN_LIST ns3-all-enabled-modules)
  set(beesensor_bench_sources helper/beesensor-bench-arms.cc)
  set(beesensor_bench_lib lib${beesensor_bench_module})
  set(beesensor_bench_libs ${${beesensor_bench_lib}})
endif()

build_lib(
  LIBNAME beesensor
  SOURCE_FILES
    ${beesensor_core_dir}/beesensor-core.cc
    ${beesensor_core_dir}/beesensor-router.cc
    ${beesensor_core_dir}/beesensor-wire.cc
    model/beesensor-header.cc
    model/beesensor-routing-protocol.cc
    helper/beesensor-helper.cc
    ${beesensor_bench_sources}
  # model/beesensor-header.h includes core/'s headers, which ns-3 does not
  # install, so it stays internal to the module and its tests; the public
  # headers forward-declare the core types they name.
  HEADER_FILES
    model/beesensor-routing-protocol.h
    helper/beesensor-helper.h
  LIBRARIES_TO_LINK ${libswarm-core} ${libcore} ${libnetwork} ${libinternet} ${beesensor_bench_libs}
  TEST_SOURCES
    ${beesensor_core_dir}/test/all-tests.cc
    ${beesensor_core_dir}/test/test-router.cc
    ${beesensor_core_dir}/test/test-skeleton.cc
    ${beesensor_core_dir}/test/test-wire.cc
    test/beesensor-test-suite.cc
)
