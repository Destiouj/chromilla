add_application(ChromillaProbe
    chromilla_probe.cpp
    chromilla_probe.r
    CREATOR CHRM
)
target_compile_features(ChromillaProbe PRIVATE cxx_std_20)
target_compile_options(ChromillaProbe PRIVATE -O2 -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(ChromillaProbe PRIVATE os9compat)
