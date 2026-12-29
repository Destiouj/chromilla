if(TARGET WTF)
    add_application(WTFProbe
        wtf_probe.cpp
        wtf_probe.r
        CREATOR CHRM
    )
    target_compile_features(WTFProbe PRIVATE cxx_std_20)
    target_compile_options(WTFProbe PRIVATE
        -O2
        -fno-exceptions
        -fno-rtti
        -Wno-unused-parameter
        -Wno-deprecated-declarations
    )
    target_link_libraries(WTFProbe PRIVATE WTF os9compat)
    message(STATUS "Chromilla Stage 1B: WTFProbe target enabled")
endif()
