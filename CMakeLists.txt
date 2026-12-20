set(STACK_JSON_SRCS
    "src/stack_json/buffer.cpp"
    "src/stack_json/chunked_buffer.cpp"
    "src/stack_json/document.cpp"
    "src/stack_json/parser.cpp"
    "src/stack_json/pretty_buffer.cpp"
    "src/stack_json/printer.cpp"
)

if(ESP_PLATFORM)
    idf_component_register(
        SRCS ${STACK_JSON_SRCS}
        INCLUDE_DIRS "src"
        REQUIRES esp_common heap
    )
    target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_26)
    add_library(stack_json::stack_json ALIAS ${COMPONENT_LIB})
    return()
endif()

cmake_minimum_required(VERSION 3.25)
project(stack_json VERSION 0.1.0 LANGUAGES CXX)

add_library(stack_json STATIC ${STACK_JSON_SRCS})
add_library(stack_json::stack_json ALIAS stack_json)

target_include_directories(stack_json PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
    $<INSTALL_INTERFACE:include>
)
target_compile_features(stack_json PUBLIC cxx_std_26)

option(STACK_JSON_BUILD_TESTS "Build stack_json unit tests, codegen, and perf targets" ${PROJECT_IS_TOP_LEVEL})
if(STACK_JSON_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
