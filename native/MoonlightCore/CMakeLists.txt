cmake_minimum_required(VERSION 3.22)

project(MoonlightCore VERSION 0.4.0 LANGUAGES CXX C)

set(CMAKE_MODULE_PATH ${CMAKE_BINARY_DIR} ${CMAKE_MODULE_PATH})
set(CMAKE_PREFIX_PATH ${CMAKE_BINARY_DIR} ${CMAKE_PREFIX_PATH})
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(THIRD_PARTY ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party)

# Source paths compiled into the library (in assert and error messages) are
# written relative to the repository.
get_filename_component(REPO_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../.. REALPATH)
add_compile_options(-ffile-prefix-map=${REPO_ROOT}/=)

# Mbed TLS: TLS for the host's HTTPS API and the crypto for pairing.
set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(USE_SHARED_MBEDTLS_LIBRARY OFF CACHE BOOL "" FORCE)
set(USE_STATIC_MBEDTLS_LIBRARY ON CACHE BOOL "" FORCE)
set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
add_subdirectory(${THIRD_PARTY}/mbedtls ${CMAKE_BINARY_DIR}/mbedtls EXCLUDE_FROM_ALL)

# libopus: decodes 5.1 surround, which is multistream Opus that Vega's own
# Opus decoder can't be configured for. Stereo still uses Vega's decoder.
set(OPUS_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_PKG_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_CMAKE_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
set(OPUS_DRED OFF CACHE BOOL "" FORCE)
set(OPUS_OSCE OFF CACHE BOOL "" FORCE)
add_subdirectory(${THIRD_PARTY}/opus ${CMAKE_BINARY_DIR}/opus EXCLUDE_FROM_ALL)
set_target_properties(opus PROPERTIES POSITION_INDEPENDENT_CODE ON)

# moonlight-common-c: the streaming and input protocols, built on Mbed TLS.
set(USE_MBEDTLS ON CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF)
# It asks for Expat, which the Vega SDK doesn't have. Only its own pairing
# code (src/Pairing.c) uses Expat, and this app does its own pairing
# (kepler/core/Pairing.cpp), so that file isn't built (below) and an empty
# target satisfies find_package(EXPAT).
add_library(EXPAT::EXPAT INTERFACE IMPORTED)
set(EXPAT_INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR} CACHE PATH "Expat is not used" FORCE)
set(EXPAT_LIBRARY expat-not-used CACHE STRING "Expat is not used" FORCE)
add_subdirectory(${THIRD_PARTY}/moonlight-common-c ${CMAKE_BINARY_DIR}/moonlight-common-c EXCLUDE_FROM_ALL)
target_compile_options(moonlight-common-c PRIVATE -Wno-error)
get_target_property(MLC_SOURCES moonlight-common-c SOURCES)
list(FILTER MLC_SOURCES EXCLUDE REGEX "/Pairing\\.c$")
set_target_properties(moonlight-common-c PROPERTIES SOURCES "${MLC_SOURCES}")

# Always build it as its releases are: its debug mode aborts the whole app on
# conditions it otherwise recovers from (a lost or damaged packet).
get_target_property(MLC_DEFINITIONS moonlight-common-c COMPILE_DEFINITIONS)
list(REMOVE_ITEM MLC_DEFINITIONS LC_DEBUG)
list(APPEND MLC_DEFINITIONS NDEBUG)
set_target_properties(moonlight-common-c PROPERTIES COMPILE_DEFINITIONS "${MLC_DEFINITIONS}")

find_package(Apmf REQUIRED)
find_package(Kepler REQUIRED)
find_package(turbomoduleAPI CONFIG REQUIRED)

# Vega media interfaces: hardware decoders (MediaTransform), the video
# surface (IMediaSurface) and the low-latency audio output (AudioStream).
kepler_add_idl_import_library(VegaMediaIdl
  PACKAGES
  com.amazon.kepler.audio
  com.amazon.kepler.buffer
  com.amazon.kepler.buffer_queue
  com.amazon.kepler.graphics
  com.amazon.kepler.media_descriptor
  com.amazon.kepler.media_transform
  com.amazon.kepler.runtime
)

set(SOURCES
  kepler/AutoLinkInit.cpp
  kepler/turbo-modules/MoonlightCore.cpp
  kepler/core/CrashReporter.cpp
  kepler/core/Http.cpp
  kepler/core/Identity.cpp
  kepler/core/Pairing.cpp
  kepler/core/HostApi.cpp
  kepler/core/Discovery.cpp
  kepler/core/WakeOnLan.cpp
  kepler/core/Xml.cpp
  kepler/core/StreamSession.cpp
  kepler/core/DecoderCapabilities.cpp
  kepler/core/DirectVideoRenderer.cpp
  kepler/core/DirectAudioRenderer.cpp
)

kepler_add_turbo_module_library(MoonlightCore SHARED ${SOURCES})

target_include_directories(MoonlightCore PRIVATE kepler)
target_link_libraries(MoonlightCore PRIVATE
  VegaMediaIdl
  moonlight-common-c
  mbedtls
  mbedx509
  mbedcrypto
  opus
)

install(TARGETS MoonlightCore)
