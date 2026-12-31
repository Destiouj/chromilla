# Classic Mac OS 9 POSIX & runtime compatibility library for WebKit / Chromilla.
add_library(chromilla_fastmem OBJECT src/fastmem.c)
target_compile_options(chromilla_fastmem PRIVATE -O2 -fno-builtin -fno-tree-loop-distribute-patterns)

add_library(os9compat STATIC
    src/os9_mman.c
    src/os9_pthread.c
    src/os9_time.c
    src/os9_sys.c
    src/os9_ot_client.c
    src/os9_http_log.c
    $<TARGET_OBJECTS:chromilla_fastmem>
)
target_include_directories(os9compat PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(os9compat PRIVATE -O2 -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(os9compat PUBLIC ThreadsLib OpenTransportLib OpenTptInternetLib m)
