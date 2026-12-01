cmake_minimum_required(VERSION 3.16)

# By default the smoke app builds with secp256k1 (MIT): only the library is
# listed, and secp256k1-frost comes from the commit pinned in its
# idf_component.yml. A local secp256k1-frost folder listed here would silently
# replace that pinned copy, so none is.
#
# -DNOSTR_SMOKE_NOSCRYPT=ON builds the noscrypt opt-in instead: it adds the
# noscrypt folder next to the repository and selects noscrypt in menuconfig
# (sdkconfig.noscrypt). Settings files only apply when sdkconfig is created, so
# use a fresh build folder and sdkconfig when switching.
option(NOSTR_SMOKE_NOSCRYPT "Build the smoke app with the noscrypt opt-in" OFF)
set(EXTRA_COMPONENT_DIRS ../../)
if(NOSTR_SMOKE_NOSCRYPT)
    list(APPEND EXTRA_COMPONENT_DIRS ../../../noscrypt)
    set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults;${CMAKE_CURRENT_LIST_DIR}/sdkconfig.noscrypt")
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(libnostr_test)
