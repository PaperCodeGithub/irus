cmake_minimum_required(VERSION 3.16)
project(irus VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)   # gnu17: POSIX and Linux APIs
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# sherpa-onnx install prefix (contains include/ and lib/)
set(SHERPA_ONNX_ROOT "" CACHE PATH "sherpa-onnx install prefix")

find_path(SHERPA_INCLUDE_DIR sherpa-onnx/c-api/c-api.h
          HINTS "${SHERPA_ONNX_ROOT}/include")
find_library(SHERPA_LIBRARY sherpa-onnx-c-api
             HINTS "${SHERPA_ONNX_ROOT}/lib")
if(NOT SHERPA_INCLUDE_DIR OR NOT SHERPA_LIBRARY)
    message(FATAL_ERROR "sherpa-onnx not found. Pass -DSHERPA_ONNX_ROOT=/path/to/sherpa-onnx")
endif()

find_path(CJSON_INCLUDE_DIR cjson/cJSON.h REQUIRED)
find_library(CJSON_LIBRARY cjson REQUIRED)
find_package(ALSA REQUIRED)

file(GLOB_RECURSE IRUS_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/*.c")

add_executable(irus ${IRUS_SOURCES})
target_include_directories(irus PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
    "${CJSON_INCLUDE_DIR}"
    "${SHERPA_INCLUDE_DIR}")
target_compile_options(irus PRIVATE -Wall -Wextra)
target_link_libraries(irus PRIVATE
    "${CJSON_LIBRARY}"
    "${SHERPA_LIBRARY}"
    ALSA::ALSA
    m)