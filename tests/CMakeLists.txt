include(FetchContent)
FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG        v1.17.0
)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

# --- Unit Tests ---
add_executable(stack_json_tests
    builder_test.cpp
    chunked_buffer_test.cpp
    document_test.cpp
    dynamic_buffer_test.cpp
    parser_test.cpp
    pretty_buffer_test.cpp
)

target_link_libraries(stack_json_tests PRIVATE
    stack_json::stack_json
    gtest_main
)

include(GoogleTest)
gtest_discover_tests(stack_json_tests)

# --- Codegen & Assembly Analysis Target ---
if(NOT Python3_EXECUTABLE AND EXISTS "C:/msys64/clang64/bin/python.exe")
    set(Python3_EXECUTABLE "C:/msys64/clang64/bin/python.exe" CACHE FILEPATH "Python 3 interpreter")
endif()
find_package(Python3 COMPONENTS Interpreter)

if(Python3_FOUND)
    add_custom_target(stack_json_codegen
        COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/codegen/run_codegen.py"
                --compiler "${CMAKE_CXX_COMPILER}"
                --build-dir "${CMAKE_BINARY_DIR}"
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        COMMENT "Building stack_json representative corpus into annotated assembly and measuring template bloat..."
        USES_TERMINAL
    )
    add_custom_target(codegen_asm DEPENDS stack_json_codegen)
endif()

# --- In-Memory Performance Benchmark ---
# Compile library sources directly into stack_json_perf so benchmarks always run
# with -O3 regardless of CMAKE_BUILD_TYPE.
add_executable(stack_json_perf
    perf/perf_main.cpp
    ${CMAKE_SOURCE_DIR}/src/stack_json/buffer.cpp
    ${CMAKE_SOURCE_DIR}/src/stack_json/chunked_buffer.cpp
    ${CMAKE_SOURCE_DIR}/src/stack_json/document.cpp
    ${CMAKE_SOURCE_DIR}/src/stack_json/parser.cpp
    ${CMAKE_SOURCE_DIR}/src/stack_json/pretty_buffer.cpp
    ${CMAKE_SOURCE_DIR}/src/stack_json/printer.cpp
)

target_include_directories(stack_json_perf PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_compile_features(stack_json_perf PRIVATE cxx_std_26)

# Benchmarks require high optimization (-O3) regardless of CMAKE_BUILD_TYPE.
# Frame pointers and CodeView debug symbols (PDB on Windows) are preserved for samply and ETW stack unwinding.
if(WIN32)
    target_compile_options(stack_json_perf PRIVATE -O3 -g -gcodeview -fno-omit-frame-pointer -DNDEBUG)
    target_link_options(stack_json_perf PRIVATE "-Wl,--pdb=${CMAKE_CURRENT_BINARY_DIR}/stack_json_perf.pdb")
else()
    target_compile_options(stack_json_perf PRIVATE -O3 -g -fno-omit-frame-pointer -DNDEBUG)
endif()

if(Python3_FOUND)
    add_custom_target(perf_bench
        COMMAND ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/perf/run_perf.py"
                --build-dir "${CMAKE_BINARY_DIR}"
                --mb 100
        DEPENDS stack_json_perf
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        COMMENT "Running stack_json in-memory performance benchmark (100 MB per workload)..."
        USES_TERMINAL
    )
endif()
