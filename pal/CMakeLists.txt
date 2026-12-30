# Stage 3B-1: Build WebKitGTK 2.44.4 Source/WebCore/PAL as static libPAL.a
# for Classic Mac OS 9 (PPC32 Big-Endian PEF, Retro68 GCC 16.1.0, C++20).

if(TARGET WTF AND EXISTS "${WEBKIT_ROOT}/Source/WebCore/PAL/pal/CMakeLists.txt")
    if(DEFINED ENV{WEBCORE_DEPS_PPC})
        set(WEBCORE_DEPS_PPC "$ENV{WEBCORE_DEPS_PPC}")
    else()
        set(WEBCORE_DEPS_PPC "$ENV{HOME}/.local/opt/webcore-deps-ppc")
    endif()

    set(PAL_ROOT "${WEBKIT_ROOT}/Source/WebCore/PAL")
    set(PAL_SRC "${PAL_ROOT}/pal")
    set(PAL_DERIVED "${CMAKE_CURRENT_BINARY_DIR}/derived")
    set(PAL_HDR_DIR "${PAL_DERIVED}/include/pal")

    file(MAKE_DIRECTORY
        "${PAL_HDR_DIR}"
        "${PAL_HDR_DIR}/crypto"
        "${PAL_HDR_DIR}/system"
        "${PAL_HDR_DIR}/text"
    )

    set(PAL_PUBLIC_HEADERS
        ExportMacros.h
        FileSizeFormatter.h
        Gunzip.h
        HysteresisActivity.h
        Logging.h
        SessionID.h
        ThreadGlobalData.h

        crypto/CryptoDigest.h

        system/Clock.h
        system/ClockGeneric.h
        system/SleepDisabler.h
        system/Sound.h
        system/SystemSleepListener.h

        text/DecodeEscapeSequences.h
        text/EncodingTables.h
        text/KillRing.h
        text/TextCodec.h
        text/TextCodecASCIIFastPath.h
        text/TextCodecCJK.h
        text/TextCodecICU.h
        text/TextCodecLatin1.h
        text/TextCodecReplacement.h
        text/TextCodecSingleByte.h
        text/TextCodecUTF16.h
        text/TextCodecUTF8.h
        text/TextCodecUserDefined.h
        text/TextEncoding.h
        text/TextEncodingDetector.h
        text/TextEncodingRegistry.h
        text/UnencodableHandling.h
    )

    foreach(_hdr ${PAL_PUBLIC_HEADERS})
        execute_process(COMMAND "${CMAKE_COMMAND}" -E create_symlink
            "${PAL_SRC}/${_hdr}" "${PAL_HDR_DIR}/${_hdr}")
    endforeach()

    set(PAL_SOURCES
        "${PAL_SRC}/FileSizeFormatter.cpp"
        "${PAL_SRC}/Logging.cpp"
        "${PAL_SRC}/SessionID.cpp"
        "${PAL_SRC}/ThreadGlobalData.cpp"
        "${PAL_SRC}/unix/LoggingUnix.cpp"

        "${PAL_SRC}/system/ClockGeneric.cpp"
        "${PAL_SRC}/system/SleepDisabler.cpp"
        "${PAL_SRC}/system/Sound.cpp"
        "${PAL_SRC}/system/SystemSleepListener.cpp"

        "${PAL_SRC}/text/EncodingTables.cpp"
        "${PAL_SRC}/text/KillRing.cpp"
        "${PAL_SRC}/text/TextCodec.cpp"
        "${PAL_SRC}/text/TextCodecCJK.cpp"
        "${PAL_SRC}/text/TextCodecICU.cpp"
        "${PAL_SRC}/text/TextCodecLatin1.cpp"
        "${PAL_SRC}/text/TextCodecReplacement.cpp"
        "${PAL_SRC}/text/TextCodecSingleByte.cpp"
        "${PAL_SRC}/text/TextCodecUTF16.cpp"
        "${PAL_SRC}/text/TextCodecUTF8.cpp"
        "${PAL_SRC}/text/TextCodecUserDefined.cpp"
        "${PAL_SRC}/text/TextEncoding.cpp"
        "${PAL_SRC}/text/TextEncodingDetectorICU.cpp"
        "${PAL_SRC}/text/TextEncodingRegistry.cpp"

        "${CMAKE_CURRENT_SOURCE_DIR}/os9_pal.cpp"
    )

    add_library(PAL STATIC ${PAL_SOURCES})
    target_compile_features(PAL PUBLIC cxx_std_20)
    target_include_directories(PAL
        PUBLIC
            "${PAL_DERIVED}/include"
        PRIVATE
            "${PAL_ROOT}"
            "${PAL_SRC}"
            "${PAL_SRC}/crypto"
            "${PAL_SRC}/system"
            "${PAL_SRC}/text"
            "${CMAKE_BINARY_DIR}/wtf/derived"
            "${CMAKE_BINARY_DIR}/wtf/derived/include"
            "${WEBKIT_ROOT}/Source/WTF"
            "${ICU_PPC_ROOT}/include"
            "${WEBCORE_DEPS_PPC}/include"
            "${CMAKE_SOURCE_DIR}/compat/os9/include"
    )
    target_compile_definitions(PAL
        PRIVATE
            BUILDING_PAL=1
        PUBLIC
            STATICALLY_LINKED_WITH_PAL=1
    )
    target_compile_options(PAL PRIVATE
        -std=gnu++20
        -Os
        -mminimal-toc
        -ffunction-sections
        -fdata-sections
        -fno-strict-aliasing
        -fno-exceptions
        -fno-rtti
        -Wno-attributes
        -Wno-deprecated-declarations
        -Wno-unused-parameter
        -Wno-unused-variable
        -Wno-unused-function
        -Wno-sign-compare
        -Wno-missing-field-initializers
        "SHELL:-include \"${CMAKE_BINARY_DIR}/wtf/derived/cmakeconfig.h\""
        "SHELL:-include \"${CMAKE_SOURCE_DIR}/webcore/webcore_config.h\""
    )
    target_link_libraries(PAL PUBLIC
        WTF
        os9compat
        "${WEBCORE_DEPS_PPC}/lib/libmbedcrypto.a"
        "${WEBCORE_DEPS_PPC}/lib/libz.a"
    )
    message(STATUS "Chromilla Stage 3B: PAL target enabled (deps: ${WEBCORE_DEPS_PPC})")
endif()
