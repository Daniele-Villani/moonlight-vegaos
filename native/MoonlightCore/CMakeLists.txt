cmake_minimum_required(VERSION 3.22)

project(MoonlightCore VERSION 0.1.0 LANGUAGES CXX C)

set(CMAKE_MODULE_PATH ${CMAKE_BINARY_DIR} ${CMAKE_MODULE_PATH})
set(CMAKE_PREFIX_PATH ${CMAKE_BINARY_DIR} ${CMAKE_PREFIX_PATH})
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(THIRD_PARTY ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party)

# Mbed TLS: TLS for the host's HTTPS API and the crypto for pairing.
set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(USE_SHARED_MBEDTLS_LIBRARY OFF CACHE BOOL "" FORCE)
set(USE_STATIC_MBEDTLS_LIBRARY ON CACHE BOOL "" FORCE)
set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
add_subdirectory(${THIRD_PARTY}/mbedtls ${CMAKE_BINARY_DIR}/mbedtls EXCLUDE_FROM_ALL)

# moonlight-common-c: the streaming and input protocols, built on Mbed TLS.
set(USE_MBEDTLS ON CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF)
add_subdirectory(${THIRD_PARTY}/moonlight-common-c ${CMAKE_BINARY_DIR}/moonlight-common-c EXCLUDE_FROM_ALL)
target_compile_options(moonlight-common-c PRIVATE -Wno-error)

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
  kepler/core/Http.cpp
  kepler/core/Identity.cpp
  kepler/core/Pairing.cpp
  kepler/core/HostApi.cpp
  kepler/core/Discovery.cpp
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
)

install(TARGETS MoonlightCore)
