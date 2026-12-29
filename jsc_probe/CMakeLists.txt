if(TARGET JavaScriptCore)
    add_application(JSCProbe
        jsc_probe.cpp
        jsc_probe.r
        CREATOR CHRM
    )
    target_compile_features(JSCProbe PRIVATE cxx_std_20)
    target_compile_options(JSCProbe PRIVATE
        -O2
        -fno-exceptions
        -fno-rtti
        -Wno-unused-parameter
        -Wno-deprecated-declarations
    )
    target_link_libraries(JSCProbe PRIVATE JavaScriptCore WTF os9compat)
    message(STATUS "Chromilla Stage 2: JSCProbe target enabled")
endif()
