if(TARGET WebCore AND TARGET JavaScriptCore AND TARGET PAL AND TARGET WTF)
    if(NOT DEFINED WEBCORE_DEPS_PPC_ROOT OR WEBCORE_DEPS_PPC_ROOT STREQUAL "")
        if(DEFINED ENV{WEBCORE_DEPS_PPC})
            set(WEBCORE_DEPS_PPC_ROOT "$ENV{WEBCORE_DEPS_PPC}")
        else()
            set(WEBCORE_DEPS_PPC_ROOT "$ENV{HOME}/.local/opt/webcore-deps-ppc")
        endif()
    endif()
    if(NOT DEFINED ICU_PPC_ROOT OR ICU_PPC_ROOT STREQUAL "")
        if(DEFINED ENV{ICU_PPC})
            set(ICU_PPC_ROOT "$ENV{ICU_PPC}")
        else()
            set(ICU_PPC_ROOT "$ENV{HOME}/.local/opt/icu-ppc")
        endif()
    endif()

    set(WEBCORE_DIR "${WEBKIT_ROOT}/Source/WebCore")

    add_library(webcore_probe_render STATIC webcore_render.cpp)
    target_compile_features(webcore_probe_render PRIVATE cxx_std_20)
    target_compile_definitions(webcore_probe_render PRIVATE
        BUILDING_WITH_CMAKE=1
        HAVE_CONFIG_H=1
        STATICALLY_LINKED_WITH_WTF=1
        STATICALLY_LINKED_WITH_JavaScriptCore=1
        STATICALLY_LINKED_WITH_PAL=1
        STATICALLY_LINKED_WITH_WebCore=1
        WTF_OS_MACOS9=1
        WTF_PLATFORM_MACOS9=1
        USE_SYSTEM_MALLOC=1
        USE_PTHREADS=1
        USE_GENERIC_EVENT_LOOP=1
        U_STATIC_IMPLEMENTATION=1
        __STDC_FORMAT_MACROS=1
        NDEBUG=1
    )
    target_compile_options(webcore_probe_render PRIVATE
        -std=gnu++20
        -Os
        -mminimal-toc
        -ffunction-sections
        -fdata-sections
        -fno-exceptions
        -fno-rtti
        -Wno-attributes
        -Wno-deprecated-declarations
        -Wno-unused-parameter
        -Wno-cpp
        "SHELL:-include ${CMAKE_BINARY_DIR}/wtf/derived/cmakeconfig.h"
        "SHELL:-include ${CMAKE_SOURCE_DIR}/webcore/webcore_config.h"
    )
    target_link_libraries(webcore_probe_render PRIVATE WebCore)
    add_dependencies(webcore_probe_render WebCore)

    add_application(WebCoreProbe
        webcore_probe.cpp
        webcore_probe.r
        CREATOR CHRM
    )
    target_compile_features(WebCoreProbe PRIVATE cxx_std_20)
    target_compile_options(WebCoreProbe PRIVATE
        -O2
        -fno-exceptions
        -fno-rtti
        -Wno-unused-parameter
        -Wno-deprecated-declarations
    )
    target_include_directories(WebCoreProbe PRIVATE
        "${ICU_PPC_ROOT}/include"
        "${CMAKE_SOURCE_DIR}/compat/os9/include"
    )
    target_link_directories(WebCoreProbe PRIVATE "${ICU_PPC_ROOT}/lib")
    add_dependencies(WebCoreProbe WebCore PAL JavaScriptCore WTF)
    target_link_libraries(WebCoreProbe PRIVATE
        webcore_probe_render
        -Wl,--start-group
        "$<TARGET_FILE:WebCore>"
        -lgcc
        "$<TARGET_FILE:PAL>"
        "$<TARGET_FILE:JavaScriptCore>"
        "$<TARGET_FILE:WTF>"
        -Wl,--end-group
        "${ICU_PPC_ROOT}/lib/libicui18n.a"
        "${ICU_PPC_ROOT}/lib/libicuuc.a"
        "${ICU_PPC_ROOT}/lib/libicudata.a"
        "${WEBCORE_DEPS_PPC_ROOT}/lib/libcairo.a"
        "${WEBCORE_DEPS_PPC_ROOT}/lib/libpixman-1.a"
        "${WEBCORE_DEPS_PPC_ROOT}/lib/libharfbuzz.a"
        "${WEBCORE_DEPS_PPC_ROOT}/lib/libfreetype.a"
        "${WEBCORE_DEPS_PPC_ROOT}/lib/libpng16.a"
        "${WEBCORE_DEPS_PPC_ROOT}/lib/libjpeg.a"
        "${WEBCORE_DEPS_PPC_ROOT}/lib/libwebpdemux.a"
        "${WEBCORE_DEPS_PPC_ROOT}/lib/libwebp.a"
        "${WEBCORE_DEPS_PPC_ROOT}/lib/libsharpyuv.a"
        "${WEBCORE_DEPS_PPC_ROOT}/lib/libxml2.a"
        "${WEBCORE_DEPS_PPC_ROOT}/lib/libsqlite3.a"
        "${WEBCORE_DEPS_PPC_ROOT}/lib/libmbedtls.a"
        "${WEBCORE_DEPS_PPC_ROOT}/lib/libmbedx509.a"
        "${WEBCORE_DEPS_PPC_ROOT}/lib/libmbedcrypto.a"
        "${WEBCORE_DEPS_PPC_ROOT}/lib/libz.a"
        os9compat
        m
    )
    message(STATUS "Chromilla Stage 3B: WebCoreProbe target enabled")
endif()
