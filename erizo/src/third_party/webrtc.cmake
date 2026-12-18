# Link the pinned WebRTC M159 build instead of the 2022 vendored subset.
if(NOT DEFINED LICODE_WEBRTC_ROOT OR LICODE_WEBRTC_ROOT STREQUAL "")
  if(DEFINED ENV{LICODE_WEBRTC_ROOT} AND NOT "$ENV{LICODE_WEBRTC_ROOT}" STREQUAL "")
    set(LICODE_WEBRTC_ROOT "$ENV{LICODE_WEBRTC_ROOT}")
  else()
    set(LICODE_WEBRTC_ROOT "$ENV{HOME}/.local/share/licode-node26-lab/libwebrtc-prefix")
  endif()
endif()

set(LICODE_WEBRTC_COMPAT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/webrtc-compat")
set(LICODE_WEBRTC_LLVM "$ENV{HOME}/.local/share/licode-node26-lab/libwebrtc/src/third_party/llvm-build/Release+Asserts/bin")
set(LICODE_M159_BRIDGE_SRC "${CMAKE_CURRENT_SOURCE_DIR}/erizo/webrtc_adapter/m159_impl.cpp")
set(LICODE_M159_BRIDGE_SO "${CMAKE_CURRENT_BINARY_DIR}/liblicode_m159.so")

if(NOT EXISTS "${LICODE_WEBRTC_ROOT}/lib/libwebrtc.a")
  message(FATAL_ERROR "Pinned WebRTC library not found at ${LICODE_WEBRTC_ROOT}/lib/libwebrtc.a. Run scripts/build-libwebrtc.sh")
endif()

if(NOT EXISTS "${LICODE_WEBRTC_ROOT}/lib/field_trials.o")
  message(FATAL_ERROR "Pinned FieldTrials object not found at ${LICODE_WEBRTC_ROOT}/lib/field_trials.o. Run scripts/build-libwebrtc.sh")
endif()

if(NOT EXISTS "${LICODE_WEBRTC_LLVM}/clang++")
  message(FATAL_ERROR "Chromium clang not found at ${LICODE_WEBRTC_LLVM}/clang++")
endif()

# Chromium objects in libwebrtc.a are LLVM bitcode, so the adapter library
# must be linked with Chromium LLD. Hide archive symbols and export only
# the licode_m159 bridge so 2022-facing adapter types can keep their names.
add_custom_command(
  OUTPUT "${LICODE_M159_BRIDGE_SO}"
  COMMAND "${LICODE_WEBRTC_LLVM}/clang++" -std=c++20 -fPIC -O2 -DNDEBUG
          -DWEBRTC_POSIX -DWEBRTC_LINUX
          -I "${CMAKE_CURRENT_SOURCE_DIR}/erizo"
          -I "${LICODE_WEBRTC_ROOT}/include"
          -I "${LICODE_WEBRTC_ROOT}/gen"
          -I "${LICODE_WEBRTC_ROOT}/include/third_party/abseil-cpp"
          -c "${LICODE_M159_BRIDGE_SRC}"
          -o "${CMAKE_CURRENT_BINARY_DIR}/m159_impl.pic.o"
  COMMAND "${CMAKE_COMMAND}" -E env "PATH=${LICODE_WEBRTC_LLVM}:$ENV{PATH}"
          "${LICODE_WEBRTC_LLVM}/clang++" -shared -fPIC -fuse-ld=lld
          -Wl,-soname,liblicode_m159.so -Wl,--exclude-libs,ALL -Wl,--no-undefined
          "${CMAKE_CURRENT_BINARY_DIR}/m159_impl.pic.o"
          "${LICODE_WEBRTC_ROOT}/lib/field_trials.o"
          "${LICODE_WEBRTC_ROOT}/lib/libwebrtc.a"
          -lpthread -ldl -lm
          -o "${LICODE_M159_BRIDGE_SO}"
  DEPENDS "${LICODE_M159_BRIDGE_SRC}" "${LICODE_WEBRTC_ROOT}/lib/libwebrtc.a"
  COMMENT "Linking hidden-symbol M159 adapter library"
  VERBATIM
)
add_custom_target(licode_m159_bridge DEPENDS "${LICODE_M159_BRIDGE_SO}")

add_library(webrtc SHARED IMPORTED)
set_target_properties(webrtc PROPERTIES
  IMPORTED_LOCATION "${LICODE_M159_BRIDGE_SO}"
  INTERFACE_INCLUDE_DIRECTORIES "${LICODE_WEBRTC_COMPAT};${LICODE_WEBRTC_ROOT}/include/third_party/abseil-cpp"
)
add_dependencies(webrtc licode_m159_bridge)

# Erizo sees the 2022-facing compat headers. M159 headers stay inside m159_impl.cpp.
include_directories(
  "${LICODE_WEBRTC_COMPAT}"
  "${LICODE_WEBRTC_ROOT}/include/third_party/abseil-cpp"
)

set(ERIZO_CMAKE_CXX_FLAGS "${ERIZO_CMAKE_CXX_FLAGS} -DWEBRTC_POSIX -DNDEBUG")

IF(${CMAKE_SYSTEM_NAME} MATCHES "Darwin")
  set(ERIZO_CMAKE_CXX_FLAGS "${ERIZO_CMAKE_CXX_FLAGS}  -fno-stack-protector -DWEBRTC_MAC")
ELSE()
  set(ERIZO_CMAKE_CXX_FLAGS "${ERIZO_CMAKE_CXX_FLAGS} -fPIC -DWEBRTC_LINUX")
ENDIF(${CMAKE_SYSTEM_NAME} MATCHES "Darwin")
