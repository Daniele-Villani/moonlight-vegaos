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
add_subdirectory(${THIRD_PARTY}/moonlight-common-c ${CMAKE_BINARY_DIR}/moonlight-common-c EXCLUDE_FROM_ALL)
target_compile_options(moonlight-common-c PRIVATE -Wno-error)

# Always build it as its releases are: its debug mode aborts the whole app on
# conditions it otherwise recovers from (a lost or damaged packet).
get_target_property(MLC_DEFINITIONS moonlight-common-c COMPILE_DEFINITIONS)
list(REMOVE_ITEM MLC_DEFINITIONS LC_DEBUG)
list(APPEND MLC_DEFINITIONS NDEBUG)
set_target_properties(moonlight-common-c PROPERTIES COMPILE_DEFINITIONS "${MLC_DEFINITIONS}")

# Mbed TLS 3.6 no longer gives a new cipher a default padding, and
# moonlight-common-c's Mbed TLS path never sets one, so AES-CBC (the audio
# stream's encryption) fails on every packet. Build a copy of
# PlatformCrypto.c that selects PKCS#7 padding right after the cipher is set
# up; the submodule itself stays untouched.
set(MLC_CRYPTO_SOURCE ${THIRD_PARTY}/moonlight-common-c/src/PlatformCrypto.c)
set(MLC_CRYPTO_PATCHED ${CMAKE_BINARY_DIR}/patched/PlatformCrypto.c)
file(READ ${MLC_CRYPTO_SOURCE} MLC_CRYPTO)
set(MLC_SETUP_CALL "if (mbedtls_cipher_setup(&ctx->ctx, mbedtls_cipher_info_from_values(MBEDTLS_CIPHER_ID_AES, keyLength * 8, cipherMode)) != 0) {
            return false;
        }")
string(FIND "${MLC_CRYPTO}" "${MLC_SETUP_CALL}" MLC_SETUP_AT)
if(MLC_SETUP_AT EQUAL -1)
  message(FATAL_ERROR "PlatformCrypto.c changed upstream: review the audio padding fix")
endif()
string(REPLACE "${MLC_SETUP_CALL}" "${MLC_SETUP_CALL}
        if (cipherMode == MBEDTLS_MODE_CBC &&
            mbedtls_cipher_set_padding_mode(&ctx->ctx, MBEDTLS_PADDING_PKCS7) != 0) {
            return false;
        }" MLC_CRYPTO "${MLC_CRYPTO}")
file(WRITE ${MLC_CRYPTO_PATCHED} "${MLC_CRYPTO}")
get_target_property(MLC_SOURCES moonlight-common-c SOURCES)
list(TRANSFORM MLC_SOURCES REPLACE ".*/PlatformCrypto\\.c$" "${MLC_CRYPTO_PATCHED}")
set_target_properties(moonlight-common-c PROPERTIES SOURCES "${MLC_SOURCES}")
target_include_directories(moonlight-common-c PRIVATE ${THIRD_PARTY}/moonlight-common-c/src)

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
