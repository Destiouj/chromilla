if(DEFINED ENV{WEBCORE_DEPS_PPC})
    set(WEBCORE_DEPS_PPC "$ENV{WEBCORE_DEPS_PPC}")
else()
    set(WEBCORE_DEPS_PPC "$ENV{HOME}/.local/opt/webcore-deps-ppc")
endif()

if(EXISTS "${WEBCORE_DEPS_PPC}/lib/libcairo.a")
    add_application(CairoProbe
        cairo_probe.cpp
        cairo_probe.r
        CREATOR CHRM
    )
    target_compile_features(CairoProbe PRIVATE cxx_std_20)
    target_compile_options(CairoProbe PRIVATE
        -O2
        -fno-exceptions
        -fno-rtti
        -Wno-unused-parameter
        -Wno-deprecated-declarations
    )
    target_include_directories(CairoProbe PRIVATE
        "${WEBCORE_DEPS_PPC}/include"
        "${WEBCORE_DEPS_PPC}/include/cairo"
        "${WEBCORE_DEPS_PPC}/include/freetype2"
        "${WEBCORE_DEPS_PPC}/include/harfbuzz"
        "${WEBCORE_DEPS_PPC}/include/libxml2"
        "${WEBCORE_DEPS_PPC}/include/pixman-1"
    )
    target_link_libraries(CairoProbe PRIVATE
        "${WEBCORE_DEPS_PPC}/lib/libcairo.a"
        "${WEBCORE_DEPS_PPC}/lib/libpixman-1.a"
        "${WEBCORE_DEPS_PPC}/lib/libharfbuzz.a"
        "${WEBCORE_DEPS_PPC}/lib/libfreetype.a"
        "${WEBCORE_DEPS_PPC}/lib/libpng16.a"
        "${WEBCORE_DEPS_PPC}/lib/libjpeg.a"
        "${WEBCORE_DEPS_PPC}/lib/libwebp.a"
        "${WEBCORE_DEPS_PPC}/lib/libsharpyuv.a"
        "${WEBCORE_DEPS_PPC}/lib/libxml2.a"
        "${WEBCORE_DEPS_PPC}/lib/libsqlite3.a"
        "${WEBCORE_DEPS_PPC}/lib/libmbedtls.a"
        "${WEBCORE_DEPS_PPC}/lib/libmbedx509.a"
        "${WEBCORE_DEPS_PPC}/lib/libmbedcrypto.a"
        "${WEBCORE_DEPS_PPC}/lib/libz.a"
        os9compat
        m
    )
    message(STATUS "Chromilla Stage 3A: CairoProbe enabled (deps: ${WEBCORE_DEPS_PPC})")
else()
    message(STATUS "Chromilla Stage 3A: CairoProbe skipped (run tools/build-webcore-deps-ppc.sh first)")
endif()
