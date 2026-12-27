# Host tests for components/cf_setup (frames, messages, HPKE, signatures, outcome feedback) against the platform's vectors.
#   cmake -S test/host -B test/host/build && cmake --build test/host/build && ctest --test-dir test/host/build --output-on-failure
# mbedTLS: the copy inside ESP-IDF ($IDF_PATH, the exact version the firmware uses), else Mbed TLS 3.6 from GitHub.
cmake_minimum_required(VERSION 3.16)
project(cf_setup_host_tests C)
set(CMAKE_C_STANDARD 11)

set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
if(DEFINED ENV{IDF_PATH} AND EXISTS "$ENV{IDF_PATH}/components/mbedtls/mbedtls/CMakeLists.txt")
    add_subdirectory("$ENV{IDF_PATH}/components/mbedtls/mbedtls" mbedtls EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(mbedtls GIT_REPOSITORY https://github.com/Mbed-TLS/mbedtls.git GIT_TAG v3.6.4 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(mbedtls)
endif()

set(ROOT "${CMAKE_CURRENT_LIST_DIR}/../..")
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_custom_command(
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/vectors.h"
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_LIST_DIR}/gen_vectors.py" "${ROOT}/docs/test-vectors/reader-v1.json" "${CMAKE_CURRENT_BINARY_DIR}/vectors.h"
    DEPENDS "${ROOT}/docs/test-vectors/reader-v1.json" "${CMAKE_CURRENT_LIST_DIR}/gen_vectors.py"
)

add_executable(cf_setup_tests
    test_main.c
    "${ROOT}/components/cf_setup/cf_bytes.c"
    "${ROOT}/components/cf_setup/cf_frame.c"
    "${ROOT}/components/cf_setup/cf_msg.c"
    "${ROOT}/components/cf_setup/cf_crypto.c"
    "${ROOT}/components/cf_setup/cf_outcome.c"
    "${CMAKE_CURRENT_BINARY_DIR}/vectors.h"
)
target_include_directories(cf_setup_tests PRIVATE "${ROOT}/components/cf_setup/include" "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_options(cf_setup_tests PRIVATE -Wall -Wextra -Werror -Wno-missing-field-initializers)
target_link_libraries(cf_setup_tests PRIVATE mbedcrypto)

enable_testing()
add_test(NAME cf_setup COMMAND cf_setup_tests)
