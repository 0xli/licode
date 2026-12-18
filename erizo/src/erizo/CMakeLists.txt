cmake_minimum_required(VERSION 2.8)

project (ERIZO)

set(ERIZO_VERSION_MAJOR 0)
set(ERIZO_VERSION_MINOR 1)
if(${ERIZO_BUILD_TYPE} STREQUAL "debug")
  message("Generating DEBUG project")
  set(CMAKE_CXX_FLAGS "-g -Wall -std=c++20 ${ERIZO_CMAKE_CXX_FLAGS}")
elseif(${ERIZO_BUILD_TYPE} STREQUAL "sanitizer")
    message("Generating SANITIZER project")
    set(CMAKE_CXX_FLAGS "-g -Wall -std=c++20 ${ERIZO_CMAKE_CXX_FLAGS} -Wdeprecated-declarations -O1 -fno-omit-frame-pointer -fsanitize=address -fno-optimize-sibling-calls")
else()
  message("Generating RELEASE project")
  set(CMAKE_CXX_FLAGS "-g -Wall -O3 -Wdeprecated-declarations -std=c++20 ${ERIZO_CMAKE_CXX_FLAGS}")
endif()


include_directories("${ERIZO_SOURCE_DIR}" "${THIRD_PARTY_INCLUDE}" "${NICER_INCLUDE}")

file(GLOB_RECURSE ERIZO_SOURCES "${ERIZO_SOURCE_DIR}/*.h" "${ERIZO_SOURCE_DIR}/*.c" "${ERIZO_SOURCE_DIR}/*.cpp" "${ERIZO_SOURCE_DIR}/*.cc")
list(FILTER ERIZO_SOURCES EXCLUDE REGEX ".*/webrtc_adapter/m159_impl\\.cpp$")

add_library(erizo SHARED ${ERIZO_SOURCES})


target_link_libraries(erizo ${GLIB_LIBRARIES} Boost::thread Boost::regex PkgConfig::APR PkgConfig::APR_UTIL ${SRTP} ${NICE} ${GTHREAD} ${SSL} ${CRYPTO} ${LIBS} webrtc nicer nrappkit PkgConfig::LOG4CXX pthread dl m)
add_dependencies(erizo licode_m159_bridge)
set_target_properties(erizo PROPERTIES BUILD_RPATH "${CMAKE_CURRENT_BINARY_DIR}/.." INSTALL_RPATH "$ORIGIN")
