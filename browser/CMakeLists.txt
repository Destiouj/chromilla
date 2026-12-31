# Stage 4: Full Interactive Chromilla Classic Mac OS 9 Browser Application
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

    add_library(chromilla_engine STATIC chromilla_engine.cpp)
    target_compile_features(chromilla_engine PRIVATE cxx_std_20)
    target_compile_definitions(chromilla_engine PRIVATE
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
    target_compile_options(chromilla_engine PRIVATE
        -std=gnu++20
        -O2
        -mminimal-toc
        -fno-exceptions
        -fno-rtti
        -Wno-attributes
        -Wno-deprecated-declarations
        -Wno-unused-parameter
        -Wno-cpp
        "SHELL:-include ${CMAKE_BINARY_DIR}/wtf/derived/cmakeconfig.h"
        "SHELL:-include ${CMAKE_SOURCE_DIR}/webcore/webcore_config.h"
    )
    target_link_libraries(chromilla_engine PRIVATE WebCore os9net)
    add_dependencies(chromilla_engine WebCore)

    execute_process(
        COMMAND git rev-parse --short=7 HEAD
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        OUTPUT_VARIABLE CHROMILLA_GIT_SHA
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    if(NOT CHROMILLA_GIT_SHA)
        set(CHROMILLA_GIT_SHA "unknown")
    endif()

    add_application(Chromilla
        chromilla_mac.cpp
        chromilla_updater.cpp
        chromilla.r
        CREATOR CHRM
    )
    target_compile_definitions(Chromilla PRIVATE
        CHROMILLA_GIT_SHA="${CHROMILLA_GIT_SHA}"
    )
    target_compile_features(Chromilla PRIVATE cxx_std_20)
    target_compile_options(Chromilla PRIVATE
        -O2
        -fno-exceptions
        -fno-rtti
        -Wno-unused-parameter
        -Wno-deprecated-declarations
    )
    target_include_directories(Chromilla PRIVATE
        "${ICU_PPC_ROOT}/include"
        "${CMAKE_SOURCE_DIR}/compat/os9/include"
        "${CMAKE_SOURCE_DIR}/webcore/os9/network"
    )
    target_link_directories(Chromilla PRIVATE "${ICU_PPC_ROOT}/lib")
    target_link_libraries(Chromilla PRIVATE
        chromilla_engine
        -Wl,--start-group
        WebCore
        PAL
        JavaScriptCore
        WTF
        -Wl,--end-group
        os9net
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
    message(STATUS "Chromilla Stage 4: Chromilla interactive browser target enabled")
endif()
