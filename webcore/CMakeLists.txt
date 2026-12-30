# Stage 3B: Build WebKitGTK 2.44.4 Source/WebCore derived sources & libWebCore.a
# for Classic Mac OS 9 (PPC32 Big-Endian PEF, Cairo software rasterizer,
# FreeType + HarfBuzz, Open Transport + Mbed TLS, JSC CLoop).

if(TARGET PAL AND TARGET JavaScriptCore AND EXISTS "${WEBKIT_ROOT}/Source/WebCore/CMakeLists.txt")
    find_program(RUBY_EXECUTABLE ruby REQUIRED)
    find_program(PYTHON3_EXECUTABLE python3 REQUIRED)
    find_program(PERL_EXECUTABLE perl REQUIRED)
    find_program(GPERF_EXECUTABLE gperf REQUIRED)
    find_program(HOST_CXX_PREPROCESSOR NAMES g++ clang++ c++ REQUIRED)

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
    set(WTF_SRC "${WEBKIT_ROOT}/Source/WTF")
    set(WTF_SCRIPTS_DIR "${WTF_SRC}/Scripts")
    set(JSC_SRC "${WEBKIT_ROOT}/Source/JavaScriptCore")
    set(JSC_SCRIPTS_DIR "${CMAKE_BINARY_DIR}/jsc/scripts")
    set(WEBCORE_DERIVED "${CMAKE_CURRENT_BINARY_DIR}/derived")

    file(MAKE_DIRECTORY "${WEBCORE_DERIVED}")

    set(CODE_GENERATOR_PREPROCESSOR "${HOST_CXX_PREPROCESSOR} -E -P -x c++")

    # Feature defines passed to CSS / IDL / UserAgentStyleSheet code generators.
    # Mirrors webcore/webcore_config.h (enabled features only).
    set(WEBCORE_FEATURE_DEFINES_LIST
        ENABLE_CSS_BOX_DECORATION_BREAK
        ENABLE_CSS_COMPOSITING
        ENABLE_CSS_CONIC_GRADIENTS
        ENABLE_DARK_MODE_CSS
        ENABLE_FILTERS_LEVEL_2
        ENABLE_INTEGRATED_LAYOUT_ENGINE
        ENABLE_INTERSECTION_OBSERVER
        ENABLE_LAYOUT_FORMATTING_CONTEXT
        ENABLE_LEGACY_CSS_VENDOR_PREFIXES
        ENABLE_PERFORMANCE_OBSERVER
        ENABLE_RESIZE_OBSERVER
        USE_CAIRO
        USE_FREETYPE
        USE_HARFBUZZ
        USE_JPEG
        USE_PNG
        USE_WEBP
    )
    string(JOIN " " WEBCORE_FEATURE_DEFINES_STR ${WEBCORE_FEATURE_DEFINES_LIST})
    set(WEBCORE_FEATURE_DEFINES_JS "LANGUAGE_JAVASCRIPT ${WEBCORE_FEATURE_DEFINES_STR}")

    set(WEBCORE_GEN_DEPS)

    # 1. ColorData.cpp (CSS named colors gperf hash table)
    add_custom_command(
        OUTPUT "${WEBCORE_DERIVED}/ColorData.cpp"
        MAIN_DEPENDENCY "${WEBCORE_DIR}/platform/ColorData.gperf"
        COMMAND ${PERL_EXECUTABLE} "${WEBCORE_DIR}/make-hash-tools.pl"
            "${WEBCORE_DERIVED}" "${WEBCORE_DIR}/platform/ColorData.gperf" "${GPERF_EXECUTABLE}"
        VERBATIM
    )
    list(APPEND WEBCORE_GEN_DEPS "${WEBCORE_DERIVED}/ColorData.cpp")

    # 2. DOMJITAbstractHeapRepository.h
    add_custom_command(
        OUTPUT "${WEBCORE_DERIVED}/DOMJITAbstractHeapRepository.h"
        MAIN_DEPENDENCY "${WEBCORE_DIR}/domjit/DOMJITAbstractHeapRepository.yaml"
        DEPENDS "${WEBCORE_DIR}/domjit/generate-abstract-heap.rb"
        COMMAND ${RUBY_EXECUTABLE} "${WEBCORE_DIR}/domjit/generate-abstract-heap.rb"
            "${WEBCORE_DIR}/domjit/DOMJITAbstractHeapRepository.yaml"
            "${WEBCORE_DERIVED}/DOMJITAbstractHeapRepository.h"
        VERBATIM
    )
    list(APPEND WEBCORE_GEN_DEPS "${WEBCORE_DERIVED}/DOMJITAbstractHeapRepository.h")

    # 3. XMLViewerCSS.h & XMLViewerJS.h
    add_custom_command(
        OUTPUT "${WEBCORE_DERIVED}/XMLViewerCSS.h" "${WEBCORE_DERIVED}/XMLViewer.min.css"
        MAIN_DEPENDENCY "${WEBCORE_DIR}/xml/XMLViewer.css"
        DEPENDS "${JSC_SCRIPTS_DIR}/xxd.pl" "${JSC_SCRIPTS_DIR}/cssmin.py"
        COMMAND ${PYTHON3_EXECUTABLE} "${JSC_SCRIPTS_DIR}/cssmin.py"
            < "${WEBCORE_DIR}/xml/XMLViewer.css" > "${WEBCORE_DERIVED}/XMLViewer.min.css"
        COMMAND ${PERL_EXECUTABLE} "${JSC_SCRIPTS_DIR}/xxd.pl"
            XMLViewer_css "${WEBCORE_DERIVED}/XMLViewer.min.css" "${WEBCORE_DERIVED}/XMLViewerCSS.h"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${WEBCORE_DERIVED}/XMLViewerJS.h" "${WEBCORE_DERIVED}/XMLViewer.min.js"
        MAIN_DEPENDENCY "${WEBCORE_DIR}/xml/XMLViewer.js"
        DEPENDS "${JSC_SCRIPTS_DIR}/xxd.pl" "${JSC_SCRIPTS_DIR}/jsmin.py"
        COMMAND ${PYTHON3_EXECUTABLE} "${JSC_SCRIPTS_DIR}/jsmin.py"
            < "${WEBCORE_DIR}/xml/XMLViewer.js" > "${WEBCORE_DERIVED}/XMLViewer.min.js"
        COMMAND ${PERL_EXECUTABLE} "${JSC_SCRIPTS_DIR}/xxd.pl"
            XMLViewer_js "${WEBCORE_DERIVED}/XMLViewer.min.js" "${WEBCORE_DERIVED}/XMLViewerJS.h"
        VERBATIM
    )
    list(APPEND WEBCORE_GEN_DEPS
        "${WEBCORE_DERIVED}/XMLViewerCSS.h"
        "${WEBCORE_DERIVED}/XMLViewerJS.h"
    )

    # 4. HTMLEntityTable.cpp
    add_custom_command(
        OUTPUT "${WEBCORE_DERIVED}/HTMLEntityTable.cpp"
        MAIN_DEPENDENCY "${WEBCORE_DIR}/html/parser/HTMLEntityNames.in"
        DEPENDS "${WEBCORE_DIR}/html/parser/create-html-entity-table"
        COMMAND ${PYTHON3_EXECUTABLE} "${WEBCORE_DIR}/html/parser/create-html-entity-table"
            -o "${WEBCORE_DERIVED}/HTMLEntityTable.cpp"
            "${WEBCORE_DIR}/html/parser/HTMLEntityNames.in"
        VERBATIM
    )
    list(APPEND WEBCORE_GEN_DEPS "${WEBCORE_DERIVED}/HTMLEntityTable.cpp")

    # 5. HTTPHeaderNames.{h,cpp}
    add_custom_command(
        OUTPUT
            "${WEBCORE_DERIVED}/HTTPHeaderNames.cpp"
            "${WEBCORE_DERIVED}/HTTPHeaderNames.gperf"
            "${WEBCORE_DERIVED}/HTTPHeaderNames.h"
            "${WEBCORE_DERIVED}/HTTPHeaderNames.serialization.in"
        MAIN_DEPENDENCY "${WEBCORE_DIR}/platform/network/HTTPHeaderNames.in"
        DEPENDS "${WEBCORE_DIR}/platform/network/create-http-header-name-table"
        WORKING_DIRECTORY "${WEBCORE_DERIVED}"
        COMMAND ${PYTHON3_EXECUTABLE} "${WEBCORE_DIR}/platform/network/create-http-header-name-table"
            "${WEBCORE_DIR}/platform/network/HTTPHeaderNames.in" "${GPERF_EXECUTABLE}"
        VERBATIM
    )
    list(APPEND WEBCORE_GEN_DEPS
        "${WEBCORE_DERIVED}/HTTPHeaderNames.cpp"
        "${WEBCORE_DERIVED}/HTTPHeaderNames.h"
    )

    # 6. CSS property names, parsing, style builder, shorthands, + CSSStyleDeclaration+PropertyNames.idl
    set(WEBCORE_CSS_PROP_OUTS
        "${WEBCORE_DERIVED}/CSSProperties.json"
        "${WEBCORE_DERIVED}/CSSPropertyNames.h"
        "${WEBCORE_DERIVED}/CSSPropertyNames.cpp"
        "${WEBCORE_DERIVED}/CSSPropertyNames.gperf"
        "${WEBCORE_DERIVED}/CSSPropertyParsing.h"
        "${WEBCORE_DERIVED}/CSSPropertyParsing.cpp"
        "${WEBCORE_DERIVED}/StyleBuilderGenerated.cpp"
        "${WEBCORE_DERIVED}/StylePropertyShorthandFunctions.h"
        "${WEBCORE_DERIVED}/StylePropertyShorthandFunctions.cpp"
        "${WEBCORE_DERIVED}/CSSStyleDeclaration+PropertyNames.idl"
    )
    add_custom_command(
        OUTPUT ${WEBCORE_CSS_PROP_OUTS}
        MAIN_DEPENDENCY "${WEBCORE_DIR}/css/process-css-properties.py"
        DEPENDS "${WEBCORE_DIR}/css/CSSProperties.json"
        WORKING_DIRECTORY "${WEBCORE_DERIVED}"
        COMMAND ${CMAKE_COMMAND} -E copy "${WEBCORE_DIR}/css/CSSProperties.json" "${WEBCORE_DERIVED}/CSSProperties.json"
        COMMAND ${PYTHON3_EXECUTABLE} "${WEBCORE_DIR}/css/process-css-properties.py"
            --defines "${WEBCORE_FEATURE_DEFINES_STR}"
            --gperf-executable "${GPERF_EXECUTABLE}"
        VERBATIM
    )
    list(APPEND WEBCORE_GEN_DEPS ${WEBCORE_CSS_PROP_OUTS})

    # 7. CSS value keywords (CSS + SVG keywords)
    set(WEBCORE_CSS_VAL_OUTS
        "${WEBCORE_DERIVED}/CSSValueKeywords.in"
        "${WEBCORE_DERIVED}/CSSValueKeywords.h"
        "${WEBCORE_DERIVED}/CSSValueKeywords.cpp"
        "${WEBCORE_DERIVED}/CSSValueKeywords.gperf"
    )
    add_custom_command(
        OUTPUT ${WEBCORE_CSS_VAL_OUTS}
        MAIN_DEPENDENCY "${WEBCORE_DIR}/css/process-css-values.py"
        DEPENDS "${WEBCORE_DIR}/css/CSSValueKeywords.in" "${WEBCORE_DIR}/css/SVGCSSValueKeywords.in"
        WORKING_DIRECTORY "${WEBCORE_DERIVED}"
        COMMAND ${PERL_EXECUTABLE} -ne "print"
            "${WEBCORE_DIR}/css/CSSValueKeywords.in"
            "${WEBCORE_DIR}/css/SVGCSSValueKeywords.in"
            > "${WEBCORE_DERIVED}/CSSValueKeywords.in"
        COMMAND ${PYTHON3_EXECUTABLE} "${WEBCORE_DIR}/css/process-css-values.py"
            --defines "${WEBCORE_FEATURE_DEFINES_STR}"
            --gperf-executable "${GPERF_EXECUTABLE}"
        VERBATIM
    )
    list(APPEND WEBCORE_GEN_DEPS ${WEBCORE_CSS_VAL_OUTS})

    # 8. CSS pseudo selectors & UserAgentParts
    set(WEBCORE_CSS_PSEUDO_OUTS
        "${WEBCORE_DERIVED}/CSSSelectorEnums.h"
        "${WEBCORE_DERIVED}/CSSSelectorInlines.h"
        "${WEBCORE_DERIVED}/SelectorPseudoClassAndCompatibilityElementMap.gperf"
        "${WEBCORE_DERIVED}/SelectorPseudoClassAndCompatibilityElementMap.cpp"
        "${WEBCORE_DERIVED}/SelectorPseudoElementMap.gperf"
        "${WEBCORE_DERIVED}/SelectorPseudoElementMap.cpp"
        "${WEBCORE_DERIVED}/UserAgentParts.cpp"
        "${WEBCORE_DERIVED}/UserAgentParts.h"
    )
    add_custom_command(
        OUTPUT ${WEBCORE_CSS_PSEUDO_OUTS}
        MAIN_DEPENDENCY "${WEBCORE_DIR}/css/process-css-pseudo-selectors.py"
        DEPENDS "${WEBCORE_DIR}/css/CSSPseudoSelectors.json"
        WORKING_DIRECTORY "${WEBCORE_DERIVED}"
        COMMAND ${CMAKE_COMMAND} -E copy "${WEBCORE_DIR}/css/CSSPseudoSelectors.json" "${WEBCORE_DERIVED}/CSSPseudoSelectors.json"
        COMMAND ${PYTHON3_EXECUTABLE} "${WEBCORE_DIR}/css/process-css-pseudo-selectors.py"
            --defines "${WEBCORE_FEATURE_DEFINES_STR}"
            --gperf-executable "${GPERF_EXECUTABLE}"
        VERBATIM
    )
    list(APPEND WEBCORE_GEN_DEPS ${WEBCORE_CSS_PSEUDO_OUTS})

    # 9. UserAgentStyleSheets & PlugInsResources
    set(WEBCORE_UA_CSS
        "${WEBCORE_DIR}/css/counterStyles.css"
        "${WEBCORE_DIR}/css/fullscreen.css"
        "${WEBCORE_DIR}/css/horizontalFormControls.css"
        "${WEBCORE_DIR}/css/html.css"
        "${WEBCORE_DIR}/css/htmlSwitchControl.css"
        "${WEBCORE_DIR}/css/mathml.css"
        "${WEBCORE_DIR}/css/plugIns.css"
        "${WEBCORE_DIR}/css/popover.css"
        "${WEBCORE_DIR}/css/quirks.css"
        "${WEBCORE_DIR}/css/ruby.css"
        "${WEBCORE_DIR}/css/svg.css"
        "${WEBCORE_DIR}/css/viewTransitions.css"
        "${WEBCORE_DIR}/html/shadow/attachmentElementShadow.css"
        "${WEBCORE_DIR}/html/shadow/imageOverlay.css"
        "${WEBCORE_DIR}/html/shadow/meterElementShadow.css"
    )
    add_custom_command(
        OUTPUT
            "${WEBCORE_DERIVED}/UserAgentStyleSheetsData.cpp"
            "${WEBCORE_DERIVED}/UserAgentStyleSheets.h"
        MAIN_DEPENDENCY "${WEBCORE_DIR}/css/make-css-file-arrays.pl"
        DEPENDS ${WEBCORE_UA_CSS} "${WEBCORE_DIR}/bindings/scripts/preprocessor.pm"
        COMMAND ${PERL_EXECUTABLE} "${WEBCORE_DIR}/css/make-css-file-arrays.pl"
            --defines "${WEBCORE_FEATURE_DEFINES_STR}"
            --preprocessor "${CODE_GENERATOR_PREPROCESSOR}"
            "${WEBCORE_DERIVED}/UserAgentStyleSheets.h"
            "${WEBCORE_DERIVED}/UserAgentStyleSheetsData.cpp"
            ${WEBCORE_UA_CSS}
        VERBATIM
    )
    add_custom_command(
        OUTPUT
            "${WEBCORE_DERIVED}/PlugInsResourcesData.cpp"
            "${WEBCORE_DERIVED}/PlugInsResources.h"
        MAIN_DEPENDENCY "${WEBCORE_DIR}/css/make-css-file-arrays.pl"
        DEPENDS "${WEBCORE_DIR}/Resources/plugIns.js" "${WEBCORE_DIR}/bindings/scripts/preprocessor.pm"
        COMMAND ${PERL_EXECUTABLE} "${WEBCORE_DIR}/css/make-css-file-arrays.pl"
            --defines "${WEBCORE_FEATURE_DEFINES_STR}"
            --preprocessor "${CODE_GENERATOR_PREPROCESSOR}"
            "${WEBCORE_DERIVED}/PlugInsResources.h"
            "${WEBCORE_DERIVED}/PlugInsResourcesData.cpp"
            "${WEBCORE_DIR}/Resources/plugIns.js"
        VERBATIM
    )
    list(APPEND WEBCORE_GEN_DEPS
        "${WEBCORE_DERIVED}/UserAgentStyleSheetsData.cpp"
        "${WEBCORE_DERIVED}/UserAgentStyleSheets.h"
        "${WEBCORE_DERIVED}/PlugInsResourcesData.cpp"
        "${WEBCORE_DERIVED}/PlugInsResources.h"
    )

    # 10. Settings.{h,cpp} & InternalSettingsGenerated.*
    set(WEBCORE_SETTINGS_TEMPLATES
        "${WEBCORE_DIR}/Scripts/SettingsTemplates/InternalSettingsGenerated.cpp.erb"
        "${WEBCORE_DIR}/Scripts/SettingsTemplates/InternalSettingsGenerated.idl.erb"
        "${WEBCORE_DIR}/Scripts/SettingsTemplates/InternalSettingsGenerated.h.erb"
        "${WEBCORE_DIR}/Scripts/SettingsTemplates/Settings.cpp.erb"
        "${WEBCORE_DIR}/Scripts/SettingsTemplates/Settings.h.erb"
    )
    set(WEBCORE_SETTINGS_OUTS
        "${WEBCORE_DERIVED}/Settings.h"
        "${WEBCORE_DERIVED}/Settings.cpp"
        "${WEBCORE_DERIVED}/InternalSettingsGenerated.h"
        "${WEBCORE_DERIVED}/InternalSettingsGenerated.cpp"
        "${WEBCORE_DERIVED}/InternalSettingsGenerated.idl"
    )
    add_custom_command(
        OUTPUT ${WEBCORE_SETTINGS_OUTS}
        MAIN_DEPENDENCY "${WEBCORE_DIR}/page/Settings.yaml"
        DEPENDS
            "${WEBCORE_DIR}/Scripts/GenerateSettings.rb"
            ${WEBCORE_SETTINGS_TEMPLATES}
            "${WTF_SCRIPTS_DIR}/Preferences/UnifiedWebPreferences.yaml"
        COMMAND ${RUBY_EXECUTABLE} "${WEBCORE_DIR}/Scripts/GenerateSettings.rb"
            --outputDir "${WEBCORE_DERIVED}"
            --template "${WEBCORE_DIR}/Scripts/SettingsTemplates/InternalSettingsGenerated.cpp.erb"
            --template "${WEBCORE_DIR}/Scripts/SettingsTemplates/InternalSettingsGenerated.idl.erb"
            --template "${WEBCORE_DIR}/Scripts/SettingsTemplates/InternalSettingsGenerated.h.erb"
            --template "${WEBCORE_DIR}/Scripts/SettingsTemplates/Settings.cpp.erb"
            --template "${WEBCORE_DIR}/Scripts/SettingsTemplates/Settings.h.erb"
            "${WTF_SCRIPTS_DIR}/Preferences/UnifiedWebPreferences.yaml"
            "${WEBCORE_DIR}/page/Settings.yaml"
        VERBATIM
    )
    list(APPEND WEBCORE_GEN_DEPS ${WEBCORE_SETTINGS_OUTS})

    # 11. WebCore JS Builtins
    set(WEBCORE_BUILTINS_JS
        "${WEBCORE_DIR}/Modules/compression/CompressionStream.js"
        "${WEBCORE_DIR}/Modules/compression/DecompressionStream.js"
        "${WEBCORE_DIR}/Modules/streams/ByteLengthQueuingStrategy.js"
        "${WEBCORE_DIR}/Modules/streams/CountQueuingStrategy.js"
        "${WEBCORE_DIR}/Modules/streams/ReadableByteStreamController.js"
        "${WEBCORE_DIR}/Modules/streams/ReadableByteStreamInternals.js"
        "${WEBCORE_DIR}/Modules/streams/ReadableStreamBYOBReader.js"
        "${WEBCORE_DIR}/Modules/streams/ReadableStreamBYOBRequest.js"
        "${WEBCORE_DIR}/Modules/streams/ReadableStreamDefaultController.js"
        "${WEBCORE_DIR}/Modules/streams/ReadableStreamInternals.js"
        "${WEBCORE_DIR}/Modules/streams/ReadableStreamDefaultReader.js"
        "${WEBCORE_DIR}/Modules/streams/StreamInternals.js"
        "${WEBCORE_DIR}/Modules/streams/TransformStreamDefaultController.js"
        "${WEBCORE_DIR}/Modules/streams/TransformStreamInternals.js"
        "${WEBCORE_DIR}/Modules/streams/WritableStreamDefaultController.js"
        "${WEBCORE_DIR}/Modules/streams/WritableStreamDefaultWriter.js"
        "${WEBCORE_DIR}/Modules/streams/WritableStreamInternals.js"
        "${WEBCORE_DIR}/dom/TextDecoderStream.js"
        "${WEBCORE_DIR}/dom/TextEncoderStream.js"
        "${WEBCORE_DIR}/bindings/js/JSDOMBindingInternals.js"
        "${WEBCORE_DIR}/inspector/CommandLineAPIModuleSource.js"
    )
    set(WEBCORE_BUILTIN_HDRS)
    foreach(_bjs ${WEBCORE_BUILTINS_JS})
        get_filename_component(_bname "${_bjs}" NAME_WE)
        add_custom_command(
            OUTPUT "${WEBCORE_DERIVED}/${_bname}Builtins.cpp" "${WEBCORE_DERIVED}/${_bname}Builtins.h"
            MAIN_DEPENDENCY "${_bjs}"
            DEPENDS "${JSC_SCRIPTS_DIR}/generate-js-builtins.py"
            COMMAND ${PYTHON3_EXECUTABLE} "${JSC_SCRIPTS_DIR}/generate-js-builtins.py"
                --framework WebCore
                --output-directory "${WEBCORE_DERIVED}"
                "${_bjs}"
            VERBATIM
        )
        list(APPEND WEBCORE_BUILTIN_HDRS "${WEBCORE_DERIVED}/${_bname}Builtins.h")
    endforeach()
    add_custom_command(
        OUTPUT
            "${WEBCORE_DERIVED}/WebCoreJSBuiltins.cpp"
            "${WEBCORE_DERIVED}/WebCoreJSBuiltinInternals.cpp"
            "${WEBCORE_DERIVED}/WebCoreJSBuiltins.h"
            "${WEBCORE_DERIVED}/WebCoreJSBuiltinInternals.h"
        DEPENDS ${WEBCORE_BUILTIN_HDRS} ${WEBCORE_BUILTINS_JS}
        COMMAND ${PYTHON3_EXECUTABLE} "${JSC_SCRIPTS_DIR}/generate-js-builtins.py"
            --wrappers-only
            --framework WebCore
            --output-directory "${WEBCORE_DERIVED}"
            ${WEBCORE_BUILTINS_JS}
        VERBATIM
    )
    list(APPEND WEBCORE_GEN_DEPS
        "${WEBCORE_DERIVED}/WebCoreJSBuiltins.cpp"
        "${WEBCORE_DERIVED}/WebCoreJSBuiltinInternals.cpp"
        "${WEBCORE_DERIVED}/WebCoreJSBuiltins.h"
        "${WEBCORE_DERIVED}/WebCoreJSBuiltinInternals.h"
    )

    # 12. DOM / Event / HTML / SVG / MathML / XLink / XMLNS / XML Names & Factories + Enums
    set(WEBCORE_MAKE_NAMES "${WEBCORE_DIR}/dom/make_names.pl")
    add_custom_command(
        OUTPUT
            "${WEBCORE_DERIVED}/HTMLNames.cpp" "${WEBCORE_DERIVED}/HTMLNames.h"
            "${WEBCORE_DERIVED}/HTMLElementFactory.cpp" "${WEBCORE_DERIVED}/HTMLElementFactory.h"
            "${WEBCORE_DERIVED}/HTMLElementTypeHelpers.h"
            "${WEBCORE_DERIVED}/JSHTMLElementWrapperFactory.cpp" "${WEBCORE_DERIVED}/JSHTMLElementWrapperFactory.h"
        DEPENDS "${WEBCORE_MAKE_NAMES}" "${WEBCORE_DIR}/html/HTMLAttributeNames.in" "${WEBCORE_DIR}/html/HTMLTagNames.in"
        COMMAND ${PERL_EXECUTABLE} "${WEBCORE_MAKE_NAMES}"
            --outputDir "${WEBCORE_DERIVED}"
            --attrs "${WEBCORE_DIR}/html/HTMLAttributeNames.in"
            --elements "${WEBCORE_DIR}/html/HTMLTagNames.in"
            --factory --wrapperFactory
        VERBATIM
    )
    add_custom_command(
        OUTPUT
            "${WEBCORE_DERIVED}/SVGNames.cpp" "${WEBCORE_DERIVED}/SVGNames.h"
            "${WEBCORE_DERIVED}/SVGElementFactory.cpp" "${WEBCORE_DERIVED}/SVGElementFactory.h"
            "${WEBCORE_DERIVED}/SVGElementTypeHelpers.h"
            "${WEBCORE_DERIVED}/JSSVGElementWrapperFactory.cpp" "${WEBCORE_DERIVED}/JSSVGElementWrapperFactory.h"
        DEPENDS "${WEBCORE_MAKE_NAMES}" "${WEBCORE_DIR}/svg/svgattrs.in" "${WEBCORE_DIR}/svg/svgtags.in"
        COMMAND ${PERL_EXECUTABLE} "${WEBCORE_MAKE_NAMES}"
            --outputDir "${WEBCORE_DERIVED}"
            --attrs "${WEBCORE_DIR}/svg/svgattrs.in"
            --elements "${WEBCORE_DIR}/svg/svgtags.in"
            --factory --wrapperFactory
        VERBATIM
    )
    add_custom_command(
        OUTPUT
            "${WEBCORE_DERIVED}/MathMLNames.cpp" "${WEBCORE_DERIVED}/MathMLNames.h"
            "${WEBCORE_DERIVED}/MathMLElementFactory.cpp" "${WEBCORE_DERIVED}/MathMLElementFactory.h"
            "${WEBCORE_DERIVED}/MathMLElementTypeHelpers.h"
            "${WEBCORE_DERIVED}/JSMathMLElementWrapperFactory.cpp" "${WEBCORE_DERIVED}/JSMathMLElementWrapperFactory.h"
        DEPENDS "${WEBCORE_MAKE_NAMES}" "${WEBCORE_DIR}/mathml/mathattrs.in" "${WEBCORE_DIR}/mathml/mathtags.in"
        COMMAND ${PERL_EXECUTABLE} "${WEBCORE_MAKE_NAMES}"
            --outputDir "${WEBCORE_DERIVED}"
            --attrs "${WEBCORE_DIR}/mathml/mathattrs.in"
            --elements "${WEBCORE_DIR}/mathml/mathtags.in"
            --factory --wrapperFactory
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${WEBCORE_DERIVED}/XLinkNames.cpp" "${WEBCORE_DERIVED}/XLinkNames.h"
        DEPENDS "${WEBCORE_MAKE_NAMES}" "${WEBCORE_DIR}/svg/xlinkattrs.in"
        COMMAND ${PERL_EXECUTABLE} "${WEBCORE_MAKE_NAMES}" --outputDir "${WEBCORE_DERIVED}" --attrs "${WEBCORE_DIR}/svg/xlinkattrs.in"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${WEBCORE_DERIVED}/XMLNSNames.cpp" "${WEBCORE_DERIVED}/XMLNSNames.h"
        DEPENDS "${WEBCORE_MAKE_NAMES}" "${WEBCORE_DIR}/xml/xmlnsattrs.in"
        COMMAND ${PERL_EXECUTABLE} "${WEBCORE_MAKE_NAMES}" --outputDir "${WEBCORE_DERIVED}" --attrs "${WEBCORE_DIR}/xml/xmlnsattrs.in"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${WEBCORE_DERIVED}/XMLNames.cpp" "${WEBCORE_DERIVED}/XMLNames.h"
        DEPENDS "${WEBCORE_MAKE_NAMES}" "${WEBCORE_DIR}/xml/xmlattrs.in"
        COMMAND ${PERL_EXECUTABLE} "${WEBCORE_MAKE_NAMES}" --outputDir "${WEBCORE_DERIVED}" --attrs "${WEBCORE_DIR}/xml/xmlattrs.in"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${WEBCORE_DERIVED}/WebKitFontFamilyNames.cpp" "${WEBCORE_DERIVED}/WebKitFontFamilyNames.h"
        DEPENDS "${WEBCORE_MAKE_NAMES}" "${WEBCORE_DIR}/css/WebKitFontFamilyNames.in"
        COMMAND ${PERL_EXECUTABLE} "${WEBCORE_MAKE_NAMES}" --outputDir "${WEBCORE_DERIVED}" --fonts "${WEBCORE_DIR}/css/WebKitFontFamilyNames.in"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${WEBCORE_DERIVED}/EventInterfaces.h" "${WEBCORE_DERIVED}/EventFactory.cpp"
        DEPENDS "${WEBCORE_DIR}/dom/make_event_factory.pl" "${WEBCORE_DIR}/dom/EventInterfaces.in"
        COMMAND ${PERL_EXECUTABLE} "${WEBCORE_DIR}/dom/make_event_factory.pl"
            --input "${WEBCORE_DIR}/dom/EventInterfaces.in" --outputDir "${WEBCORE_DERIVED}"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${WEBCORE_DERIVED}/EventTargetInterfaces.h" "${WEBCORE_DERIVED}/EventTargetFactory.cpp"
        DEPENDS "${WEBCORE_DIR}/dom/make_event_factory.pl" "${WEBCORE_DIR}/dom/EventTargetFactory.in"
        COMMAND ${PERL_EXECUTABLE} "${WEBCORE_DIR}/dom/make_event_factory.pl"
            --input "${WEBCORE_DIR}/dom/EventTargetFactory.in" --outputDir "${WEBCORE_DERIVED}"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${WEBCORE_DERIVED}/EventNames.h" "${WEBCORE_DERIVED}/EventNames.cpp"
        DEPENDS "${WEBCORE_DIR}/dom/make-event-names.py" "${WEBCORE_DIR}/dom/EventNames.json"
        WORKING_DIRECTORY "${WEBCORE_DERIVED}"
        COMMAND ${PYTHON3_EXECUTABLE} "${WEBCORE_DIR}/dom/make-event-names.py"
            --event-names "${WEBCORE_DIR}/dom/EventNames.json"
        VERBATIM
    )
    foreach(_enum TagName NodeName Namespace)
        add_custom_command(
            OUTPUT "${WEBCORE_DERIVED}/${_enum}.cpp" "${WEBCORE_DERIVED}/${_enum}.h"
            DEPENDS
                "${WEBCORE_MAKE_NAMES}"
                "${WEBCORE_DIR}/html/HTMLTagNames.in" "${WEBCORE_DIR}/svg/svgtags.in" "${WEBCORE_DIR}/mathml/mathtags.in"
                "${WEBCORE_DIR}/html/HTMLAttributeNames.in" "${WEBCORE_DIR}/mathml/mathattrs.in"
                "${WEBCORE_DIR}/svg/svgattrs.in" "${WEBCORE_DIR}/svg/xlinkattrs.in"
                "${WEBCORE_DIR}/xml/xmlattrs.in" "${WEBCORE_DIR}/xml/xmlnsattrs.in"
            COMMAND ${PERL_EXECUTABLE} "${WEBCORE_MAKE_NAMES}"
                --outputDir "${WEBCORE_DERIVED}" --enum ${_enum}
                --elements "${WEBCORE_DIR}/html/HTMLTagNames.in"
                --elements "${WEBCORE_DIR}/svg/svgtags.in"
                --elements "${WEBCORE_DIR}/mathml/mathtags.in"
                --attrs "${WEBCORE_DIR}/html/HTMLAttributeNames.in"
                --attrs "${WEBCORE_DIR}/mathml/mathattrs.in"
                --attrs "${WEBCORE_DIR}/svg/svgattrs.in"
                --attrs "${WEBCORE_DIR}/svg/xlinkattrs.in"
                --attrs "${WEBCORE_DIR}/xml/xmlattrs.in"
                --attrs "${WEBCORE_DIR}/xml/xmlnsattrs.in"
            VERBATIM
        )
        list(APPEND WEBCORE_GEN_DEPS "${WEBCORE_DERIVED}/${_enum}.cpp" "${WEBCORE_DERIVED}/${_enum}.h")
    endforeach()
    list(APPEND WEBCORE_GEN_DEPS
        "${WEBCORE_DERIVED}/HTMLNames.cpp" "${WEBCORE_DERIVED}/HTMLElementFactory.cpp" "${WEBCORE_DERIVED}/JSHTMLElementWrapperFactory.cpp"
        "${WEBCORE_DERIVED}/SVGNames.cpp" "${WEBCORE_DERIVED}/SVGElementFactory.cpp" "${WEBCORE_DERIVED}/JSSVGElementWrapperFactory.cpp"
        "${WEBCORE_DERIVED}/MathMLNames.cpp"
        "${WEBCORE_DERIVED}/XLinkNames.cpp" "${WEBCORE_DERIVED}/XMLNSNames.cpp" "${WEBCORE_DERIVED}/XMLNames.cpp"
        "${WEBCORE_DERIVED}/WebKitFontFamilyNames.cpp"
        "${WEBCORE_DERIVED}/EventInterfaces.h" "${WEBCORE_DERIVED}/EventFactory.cpp"
        "${WEBCORE_DERIVED}/EventTargetInterfaces.h" "${WEBCORE_DERIVED}/EventTargetFactory.cpp"
        "${WEBCORE_DERIVED}/EventNames.h" "${WEBCORE_DERIVED}/EventNames.cpp"
    )

    # 13. WebIDL -> JS*.{h,cpp} bindings (extracted verbatim from upstream WebCore/CMakeLists.txt)
    execute_process(
        COMMAND ${PYTHON3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tools/extract-webcore-idls.py"
            "${WEBCORE_DIR}/CMakeLists.txt" --cmake-list
        OUTPUT_VARIABLE WEBCORE_IDL_REL_LIST
        RESULT_VARIABLE _idl_rc
    )
    if(NOT _idl_rc EQUAL 0)
        message(FATAL_ERROR "extract-webcore-idls.py failed (${_idl_rc})")
    endif()

    set(WEBCORE_IDL_ABS)
    foreach(_idl ${WEBCORE_IDL_REL_LIST})
        list(APPEND WEBCORE_IDL_ABS "${WEBCORE_DIR}/${_idl}")
    endforeach()
    list(APPEND WEBCORE_IDL_ABS "${WEBCORE_DERIVED}/CSSStyleDeclaration+PropertyNames.idl")

    set(_idl_list_file "${CMAKE_CURRENT_BINARY_DIR}/webcore_idl_files.tmp")
    string(JOIN "\n" _idl_list_content ${WEBCORE_IDL_ABS})
    file(WRITE "${_idl_list_file}" "${_idl_list_content}\n")

    include(ProcessorCount)
    ProcessorCount(_nproc)
    if(NOT _nproc OR _nproc LESS 1)
        set(_nproc 4)
    endif()

    set(WEBCORE_GEN_JS_SOURCES)
    set(WEBCORE_GEN_JS_HEADERS)
    foreach(_idl ${WEBCORE_IDL_ABS})
        get_filename_component(_idl_name "${_idl}" NAME_WE)
        list(APPEND WEBCORE_GEN_JS_SOURCES "${WEBCORE_DERIVED}/JS${_idl_name}.cpp")
        list(APPEND WEBCORE_GEN_JS_HEADERS "${WEBCORE_DERIVED}/JS${_idl_name}.h")
    endforeach()

    set(WEBCORE_BINDINGS_STAMP "${WEBCORE_DERIVED}/WebCoreBindings.stamp")
    add_custom_command(
        OUTPUT
            "${WEBCORE_BINDINGS_STAMP}"
            "${WEBCORE_DERIVED}/DOMIsoSubspaces.h"
            "${WEBCORE_DERIVED}/DOMClientIsoSubspaces.h"
            "${WEBCORE_DERIVED}/DOMConstructors.h"
            "${WEBCORE_DERIVED}/LocalDOMWindowConstructors.idl"
            "${WEBCORE_DERIVED}/WorkerGlobalScopeConstructors.idl"
            "${WEBCORE_DERIVED}/ShadowRealmGlobalScopeConstructors.idl"
            "${WEBCORE_DERIVED}/DedicatedWorkerGlobalScopeConstructors.idl"
            "${WEBCORE_DERIVED}/ServiceWorkerGlobalScopeConstructors.idl"
            "${WEBCORE_DERIVED}/SharedWorkerGlobalScopeConstructors.idl"
            "${WEBCORE_DERIVED}/WorkletGlobalScopeConstructors.idl"
            "${WEBCORE_DERIVED}/PaintWorkletGlobalScopeConstructors.idl"
            "${WEBCORE_DERIVED}/AudioWorkletGlobalScopeConstructors.idl"
        BYPRODUCTS
            ${WEBCORE_GEN_JS_SOURCES}
            ${WEBCORE_GEN_JS_HEADERS}
        DEPENDS
            "${WEBCORE_DERIVED}/CSSStyleDeclaration+PropertyNames.idl"
            "${WEBCORE_DERIVED}/Settings.h"
            "${WEBCORE_DIR}/bindings/scripts/generate-bindings-all.pl"
            "${WEBCORE_DIR}/bindings/scripts/IDLAttributes.json"
            "${_idl_list_file}"
        WORKING_DIRECTORY "${WEBCORE_DIR}"
        COMMAND ${PERL_EXECUTABLE} "${WEBCORE_DIR}/bindings/scripts/generate-bindings-all.pl"
            --defines "${WEBCORE_FEATURE_DEFINES_JS}"
            --generator JS
            --outputDir "${WEBCORE_DERIVED}"
            --idlFilesList "${_idl_list_file}"
            --idlFileNamesList "${_idl_list_file}"
            --ppIDLFilesList "${_idl_list_file}"
            --preprocessor "${CODE_GENERATOR_PREPROCESSOR}"
            --idlAttributesFile "${WEBCORE_DIR}/bindings/scripts/IDLAttributes.json"
            --supplementalDependencyFile "${WEBCORE_DERIVED}/supplemental_dependency.tmp"
            --numOfJobs ${_nproc}
            --ppExtraOutput "${WEBCORE_DERIVED}/DOMIsoSubspaces.h"
            --ppExtraOutput "${WEBCORE_DERIVED}/DOMClientIsoSubspaces.h"
            --ppExtraOutput "${WEBCORE_DERIVED}/DOMConstructors.h"
            --ppExtraOutput "${WEBCORE_DERIVED}/LocalDOMWindowConstructors.idl"
            --ppExtraOutput "${WEBCORE_DERIVED}/WorkerGlobalScopeConstructors.idl"
            --ppExtraOutput "${WEBCORE_DERIVED}/ShadowRealmGlobalScopeConstructors.idl"
            --ppExtraOutput "${WEBCORE_DERIVED}/DedicatedWorkerGlobalScopeConstructors.idl"
            --ppExtraArgs --isoSubspacesHeaderFile --ppExtraArgs "${WEBCORE_DERIVED}/DOMIsoSubspaces.h"
            --ppExtraArgs --clientISOSubspacesHeaderFile --ppExtraArgs "${WEBCORE_DERIVED}/DOMClientIsoSubspaces.h"
            --ppExtraArgs --constructorsHeaderFile --ppExtraArgs "${WEBCORE_DERIVED}/DOMConstructors.h"
            --ppExtraArgs --windowConstructorsFile --ppExtraArgs "${WEBCORE_DERIVED}/LocalDOMWindowConstructors.idl"
            --ppExtraArgs --workerGlobalScopeConstructorsFile --ppExtraArgs "${WEBCORE_DERIVED}/WorkerGlobalScopeConstructors.idl"
            --ppExtraArgs --shadowRealmGlobalScopeConstructorsFile --ppExtraArgs "${WEBCORE_DERIVED}/ShadowRealmGlobalScopeConstructors.idl"
            --ppExtraArgs --dedicatedWorkerGlobalScopeConstructorsFile --ppExtraArgs "${WEBCORE_DERIVED}/DedicatedWorkerGlobalScopeConstructors.idl"
            --ppExtraArgs --serviceWorkerGlobalScopeConstructorsFile --ppExtraArgs "${WEBCORE_DERIVED}/ServiceWorkerGlobalScopeConstructors.idl"
            --ppExtraArgs --sharedWorkerGlobalScopeConstructorsFile --ppExtraArgs "${WEBCORE_DERIVED}/SharedWorkerGlobalScopeConstructors.idl"
            --ppExtraArgs --workletGlobalScopeConstructorsFile --ppExtraArgs "${WEBCORE_DERIVED}/WorkletGlobalScopeConstructors.idl"
            --ppExtraArgs --paintWorkletGlobalScopeConstructorsFile --ppExtraArgs "${WEBCORE_DERIVED}/PaintWorkletGlobalScopeConstructors.idl"
            --ppExtraArgs --audioWorkletGlobalScopeConstructorsFile --ppExtraArgs "${WEBCORE_DERIVED}/AudioWorkletGlobalScopeConstructors.idl"
        COMMAND "${CMAKE_COMMAND}" -E touch "${WEBCORE_BINDINGS_STAMP}"
        COMMENT "Generate WebCore WebIDL JS bindings (${_nproc} jobs)"
        VERBATIM
    )
    list(APPEND WEBCORE_GEN_DEPS "${WEBCORE_BINDINGS_STAMP}")

    add_custom_target(WebCoreDerivedSources DEPENDS ${WEBCORE_GEN_DEPS})

    # ------------------------------------------------------------------
    # Stage 3B-2: libWebCore.a (Unified Sources + Cairo + FreeType/HarfBuzz
    # + ImageDecoders + Classic Mac OS 9 platform shims)
    # ------------------------------------------------------------------
    file(MAKE_DIRECTORY "${WEBCORE_DERIVED}/unified-sources")
    execute_process(
        COMMAND ${RUBY_EXECUTABLE} "${WTF_SCRIPTS_DIR}/generate-unified-source-bundles.rb"
            "--derived-sources-path" "${WEBCORE_DERIVED}"
            "--source-tree-path" "${WEBCORE_DIR}"
            "--max-bundle-size" "12"
            "${WEBCORE_DIR}/Sources.txt"
            "${WEBCORE_DIR}/platform/SourcesCairo.txt"
        OUTPUT_VARIABLE WEBCORE_UNIFIED_RAW
        RESULT_VARIABLE WEBCORE_UNIFIED_RC
    )
    if(NOT WEBCORE_UNIFIED_RC EQUAL 0)
        message(FATAL_ERROR "generate-unified-source-bundles.rb failed for WebCore (${WEBCORE_UNIFIED_RC})")
    endif()

    set(WEBCORE_SOURCES
        # Derived .cpp files NOT already listed in Sources.txt
        "${WEBCORE_DERIVED}/HTTPHeaderNames.cpp"
        "${WEBCORE_DERIVED}/CSSPropertyNames.cpp"
        "${WEBCORE_DERIVED}/SelectorPseudoClassAndCompatibilityElementMap.cpp"
        "${WEBCORE_DERIVED}/SelectorPseudoElementMap.cpp"
        "${WEBCORE_DERIVED}/UserAgentParts.cpp"
        "${WEBCORE_DERIVED}/Settings.cpp"
        "${WEBCORE_DERIVED}/HTMLNames.cpp"
        "${WEBCORE_DERIVED}/SVGNames.cpp"
        "${WEBCORE_DERIVED}/MathMLNames.cpp"
        "${WEBCORE_DERIVED}/XLinkNames.cpp"
        "${WEBCORE_DERIVED}/XMLNSNames.cpp"
        "${WEBCORE_DERIVED}/XMLNames.cpp"
        "${WEBCORE_DERIVED}/WebKitFontFamilyNames.cpp"
        "${WEBCORE_DERIVED}/TagName.cpp"
        "${WEBCORE_DERIVED}/NodeName.cpp"
        "${WEBCORE_DERIVED}/Namespace.cpp"

        # HarfBuzz + Cairo text shaping
        "${WEBCORE_DIR}/platform/graphics/harfbuzz/ComplexTextControllerHarfBuzz.cpp"
        "${WEBCORE_DIR}/platform/graphics/harfbuzz/DrawGlyphsRecorderHarfBuzz.cpp"
        "${WEBCORE_DIR}/platform/graphics/harfbuzz/FontDescriptionHarfBuzz.cpp"
        "${WEBCORE_DIR}/platform/graphics/cairo/FontCairoHarfbuzzNG.cpp"
        "${WEBCORE_DIR}/platform/graphics/opentype/OpenTypeVerticalData.cpp"

        # ImageDecoders (PNG / JPEG / WebP / GIF / BMP / ICO -> Cairo)
        "${WEBCORE_DIR}/platform/image-decoders/ScalableImageDecoder.cpp"
        "${WEBCORE_DIR}/platform/image-decoders/ScalableImageDecoderFrame.cpp"
        "${WEBCORE_DIR}/platform/image-decoders/bmp/BMPImageDecoder.cpp"
        "${WEBCORE_DIR}/platform/image-decoders/bmp/BMPImageReader.cpp"
        "${WEBCORE_DIR}/platform/image-decoders/gif/GIFImageDecoder.cpp"
        "${WEBCORE_DIR}/platform/image-decoders/gif/GIFImageReader.cpp"
        "${WEBCORE_DIR}/platform/image-decoders/ico/ICOImageDecoder.cpp"
        "${WEBCORE_DIR}/platform/image-decoders/jpeg/JPEGImageDecoder.cpp"
        "${WEBCORE_DIR}/platform/image-decoders/png/PNGImageDecoder.cpp"
        "${WEBCORE_DIR}/platform/image-decoders/webp/WEBPImageDecoder.cpp"
        "${WEBCORE_DIR}/platform/image-decoders/cairo/ImageBackingStoreCairo.cpp"

        # Portable generic / ICU / unix platform sources
        "${WEBCORE_DIR}/platform/generic/KeyedDecoderGeneric.cpp"
        "${WEBCORE_DIR}/platform/generic/KeyedEncoderGeneric.cpp"
        "${WEBCORE_DIR}/platform/generic/ScrollbarsControllerGeneric.cpp"
        "${WEBCORE_DIR}/platform/text/Hyphenation.cpp"
        "${WEBCORE_DIR}/platform/text/LocaleICU.cpp"
        "${WEBCORE_DIR}/platform/unix/LoggingUnix.cpp"

        # Classic Mac OS 9 platform, network, and font engine (no Fontconfig/GLib)
        "${CMAKE_CURRENT_SOURCE_DIR}/os9/fonts/FontPlatformDataOS9.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/os9/fonts/FontCacheOS9.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/os9/fonts/FontCustomPlatformDataOS9.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/os9/fonts/SimpleFontDataOS9.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/os9/fonts/GlyphPageTreeNodeOS9.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/os9/network/NetworkOS9.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/os9/network/OS9LoaderStrategy.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/os9/platform/PlatformOS9.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/os9/platform/PlatformStubsOS9.cpp"
    )

    foreach(_src IN LISTS WEBCORE_UNIFIED_RAW)
        string(STRIP "${_src}" _src)
        if(_src STREQUAL "")
            continue()
        endif()
        if(EXISTS "${_src}")
            list(APPEND WEBCORE_SOURCES "${_src}")
        elseif(EXISTS "${WEBCORE_DIR}/${_src}")
            list(APPEND WEBCORE_SOURCES "${WEBCORE_DIR}/${_src}")
        else()
            list(APPEND WEBCORE_SOURCES "${WEBCORE_DERIVED}/${_src}")
        endif()
    endforeach()

    set(WEBCORE_INCLUDE_DIRS
        "${WEBCORE_DERIVED}"
        "${CMAKE_CURRENT_SOURCE_DIR}/os9/network"
        "${WEBCORE_DIR}"
        "${WEBCORE_DIR}/Modules/ShapeDetection"
        "${WEBCORE_DIR}/Modules/ShapeDetection/Interfaces"
        "${WEBCORE_DIR}/Modules/WebGPU"
        "${WEBCORE_DIR}/Modules/WebGPU/InternalAPI"
        "${WEBCORE_DIR}/Modules/WebGPU/Implementation"
        "${WEBCORE_DIR}/Modules/airplay"
        "${WEBCORE_DIR}/Modules/applepay"
        "${WEBCORE_DIR}/Modules/applepay/paymentrequest"
        "${WEBCORE_DIR}/Modules/applicationmanifest"
        "${WEBCORE_DIR}/Modules/async-clipboard"
        "${WEBCORE_DIR}/Modules/audiosession"
        "${WEBCORE_DIR}/Modules/badge"
        "${WEBCORE_DIR}/Modules/beacon"
        "${WEBCORE_DIR}/Modules/cache"
        "${WEBCORE_DIR}/Modules/compression"
        "${WEBCORE_DIR}/Modules/contact-picker"
        "${WEBCORE_DIR}/Modules/cookie-consent"
        "${WEBCORE_DIR}/Modules/cookie-store"
        "${WEBCORE_DIR}/Modules/credentialmanagement"
        "${WEBCORE_DIR}/Modules/encryptedmedia"
        "${WEBCORE_DIR}/Modules/encryptedmedia/legacy"
        "${WEBCORE_DIR}/Modules/entriesapi"
        "${WEBCORE_DIR}/Modules/fetch"
        "${WEBCORE_DIR}/Modules/filesystemaccess"
        "${WEBCORE_DIR}/Modules/geolocation"
        "${WEBCORE_DIR}/Modules/highlight"
        "${WEBCORE_DIR}/Modules/indexeddb"
        "${WEBCORE_DIR}/Modules/indexeddb/client"
        "${WEBCORE_DIR}/Modules/indexeddb/server"
        "${WEBCORE_DIR}/Modules/indexeddb/shared"
        "${WEBCORE_DIR}/Modules/mediacapabilities"
        "${WEBCORE_DIR}/Modules/mediacontrols"
        "${WEBCORE_DIR}/Modules/mediarecorder"
        "${WEBCORE_DIR}/Modules/mediasession"
        "${WEBCORE_DIR}/Modules/mediasource"
        "${WEBCORE_DIR}/Modules/mediastream"
        "${WEBCORE_DIR}/Modules/model-element"
        "${WEBCORE_DIR}/Modules/model-element/dummy"
        "${WEBCORE_DIR}/Modules/navigatorcontentutils"
        "${WEBCORE_DIR}/Modules/notifications"
        "${WEBCORE_DIR}/Modules/paymentrequest"
        "${WEBCORE_DIR}/Modules/permissions"
        "${WEBCORE_DIR}/Modules/pictureinpicture"
        "${WEBCORE_DIR}/Modules/plugins"
        "${WEBCORE_DIR}/Modules/push-api"
        "${WEBCORE_DIR}/Modules/remoteplayback"
        "${WEBCORE_DIR}/Modules/reporting"
        "${WEBCORE_DIR}/Modules/screen-wake-lock"
        "${WEBCORE_DIR}/Modules/speech"
        "${WEBCORE_DIR}/Modules/storage"
        "${WEBCORE_DIR}/Modules/streams"
        "${WEBCORE_DIR}/Modules/web-locks"
        "${WEBCORE_DIR}/Modules/webaudio"
        "${WEBCORE_DIR}/Modules/webauthn"
        "${WEBCORE_DIR}/Modules/webauthn/cbor"
        "${WEBCORE_DIR}/Modules/webauthn/fido"
        "${WEBCORE_DIR}/Modules/webcodecs"
        "${WEBCORE_DIR}/Modules/webdatabase"
        "${WEBCORE_DIR}/Modules/webdriver"
        "${WEBCORE_DIR}/Modules/websockets"
        "${WEBCORE_DIR}/Modules/webtransport"
        "${WEBCORE_DIR}/Modules/webxr"
        "${WEBCORE_DIR}/accessibility"
        "${WEBCORE_DIR}/accessibility/isolatedtree"
        "${WEBCORE_DIR}/animation"
        "${WEBCORE_DIR}/bindings"
        "${WEBCORE_DIR}/bindings/js"
        "${WEBCORE_DIR}/bridge"
        "${WEBCORE_DIR}/bridge/c"
        "${WEBCORE_DIR}/bridge/jsc"
        "${WEBCORE_DIR}/contentextensions"
        "${WEBCORE_DIR}/crypto"
        "${WEBCORE_DIR}/crypto/algorithms"
        "${WEBCORE_DIR}/crypto/keys"
        "${WEBCORE_DIR}/crypto/parameters"
        "${WEBCORE_DIR}/css"
        "${WEBCORE_DIR}/css/calc"
        "${WEBCORE_DIR}/css/color"
        "${WEBCORE_DIR}/css/parser"
        "${WEBCORE_DIR}/css/query"
        "${WEBCORE_DIR}/css/typedom"
        "${WEBCORE_DIR}/css/typedom/color"
        "${WEBCORE_DIR}/css/typedom/numeric"
        "${WEBCORE_DIR}/css/typedom/transform"
        "${WEBCORE_DIR}/cssjit"
        "${WEBCORE_DIR}/dom"
        "${WEBCORE_DIR}/dom/messageports"
        "${WEBCORE_DIR}/domjit"
        "${WEBCORE_DIR}/editing"
        "${WEBCORE_DIR}/fileapi"
        "${WEBCORE_DIR}/history"
        "${WEBCORE_DIR}/html"
        "${WEBCORE_DIR}/html/canvas"
        "${WEBCORE_DIR}/html/forms"
        "${WEBCORE_DIR}/html/parser"
        "${WEBCORE_DIR}/html/shadow"
        "${WEBCORE_DIR}/html/track"
        "${WEBCORE_DIR}/inspector"
        "${WEBCORE_DIR}/inspector/agents"
        "${WEBCORE_DIR}/inspector/agents/page"
        "${WEBCORE_DIR}/inspector/agents/worker"
        "${WEBCORE_DIR}/layout"
        "${WEBCORE_DIR}/layout/formattingContexts"
        "${WEBCORE_DIR}/layout/formattingContexts/block"
        "${WEBCORE_DIR}/layout/formattingContexts/block/tablewrapper"
        "${WEBCORE_DIR}/layout/formattingContexts/flex"
        "${WEBCORE_DIR}/layout/floats"
        "${WEBCORE_DIR}/layout/formattingContexts/inline"
        "${WEBCORE_DIR}/layout/formattingContexts/inline/display"
        "${WEBCORE_DIR}/layout/formattingContexts/inline/invalidation"
        "${WEBCORE_DIR}/layout/formattingContexts/inline/ruby"
        "${WEBCORE_DIR}/layout/formattingContexts/inline/text"
        "${WEBCORE_DIR}/layout/integration"
        "${WEBCORE_DIR}/layout/integration/flex"
        "${WEBCORE_DIR}/layout/integration/inline"
        "${WEBCORE_DIR}/layout/layouttree"
        "${WEBCORE_DIR}/layout/formattingContexts/table"
        "${WEBCORE_DIR}/loader"
        "${WEBCORE_DIR}/loader/appcache"
        "${WEBCORE_DIR}/loader/archive"
        "${WEBCORE_DIR}/loader/archive/mhtml"
        "${WEBCORE_DIR}/loader/cache"
        "${WEBCORE_DIR}/loader/icon"
        "${WEBCORE_DIR}/mathml"
        "${WEBCORE_DIR}/page"
        "${WEBCORE_DIR}/page/csp"
        "${WEBCORE_DIR}/page/scrolling"
        "${WEBCORE_DIR}/page/text-extraction"
        "${WEBCORE_DIR}/platform"
        "${WEBCORE_DIR}/platform/animation"
        "${WEBCORE_DIR}/platform/audio"
        "${WEBCORE_DIR}/platform/calc"
        "${WEBCORE_DIR}/platform/encryptedmedia"
        "${WEBCORE_DIR}/platform/gamepad"
        "${WEBCORE_DIR}/platform/generic"
        "${WEBCORE_DIR}/platform/graphics"
        "${WEBCORE_DIR}/platform/graphics/cairo"
        "${WEBCORE_DIR}/platform/graphics/controls"
        "${WEBCORE_DIR}/platform/graphics/cpu/arm"
        "${WEBCORE_DIR}/platform/graphics/cpu/arm/filters"
        "${WEBCORE_DIR}/platform/graphics/displaylists"
        "${WEBCORE_DIR}/platform/graphics/filters"
        "${WEBCORE_DIR}/platform/graphics/filters/software"
        "${WEBCORE_DIR}/platform/graphics/freetype"
        "${WEBCORE_DIR}/platform/graphics/harfbuzz"
        "${WEBCORE_DIR}/platform/graphics/harfbuzz/ng"
        "${WEBCORE_DIR}/platform/graphics/iso"
        "${WEBCORE_DIR}/platform/graphics/opentype"
        "${WEBCORE_DIR}/platform/graphics/transforms"
        "${WEBCORE_DIR}/platform/image-decoders"
        "${WEBCORE_DIR}/platform/image-decoders/avif"
        "${WEBCORE_DIR}/platform/image-decoders/bmp"
        "${WEBCORE_DIR}/platform/image-decoders/gif"
        "${WEBCORE_DIR}/platform/image-decoders/ico"
        "${WEBCORE_DIR}/platform/image-decoders/jpeg"
        "${WEBCORE_DIR}/platform/image-decoders/jpegxl"
        "${WEBCORE_DIR}/platform/image-decoders/png"
        "${WEBCORE_DIR}/platform/image-decoders/webp"
        "${WEBCORE_DIR}/platform/mediacapabilities"
        "${WEBCORE_DIR}/platform/mediarecorder"
        "${WEBCORE_DIR}/platform/mediastream"
        "${WEBCORE_DIR}/platform/mock"
        "${WEBCORE_DIR}/platform/mock/mediasource"
        "${WEBCORE_DIR}/platform/network"
        "${WEBCORE_DIR}/platform/sql"
        "${WEBCORE_DIR}/platform/text"
        "${WEBCORE_DIR}/platform/xr"
        "${WEBCORE_DIR}/plugins"
        "${WEBCORE_DIR}/rendering"
        "${WEBCORE_DIR}/rendering/line"
        "${WEBCORE_DIR}/rendering/mathml"
        "${WEBCORE_DIR}/rendering/shapes"
        "${WEBCORE_DIR}/rendering/style"
        "${WEBCORE_DIR}/rendering/svg"
        "${WEBCORE_DIR}/rendering/svg/legacy"
        "${WEBCORE_DIR}/rendering/updating"
        "${WEBCORE_DIR}/replay"
        "${WEBCORE_DIR}/storage"
        "${WEBCORE_DIR}/style"
        "${WEBCORE_DIR}/svg"
        "${WEBCORE_DIR}/svg/animation"
        "${WEBCORE_DIR}/svg/graphics"
        "${WEBCORE_DIR}/svg/graphics/filters"
        "${WEBCORE_DIR}/svg/properties"
        "${WEBCORE_DIR}/websockets"
        "${WEBCORE_DIR}/workers"
        "${WEBCORE_DIR}/workers/service"
        "${WEBCORE_DIR}/workers/service/background-fetch"
        "${WEBCORE_DIR}/workers/service/context"
        "${WEBCORE_DIR}/workers/service/server"
        "${WEBCORE_DIR}/workers/shared"
        "${WEBCORE_DIR}/workers/shared/context"
        "${WEBCORE_DIR}/worklets"
        "${WEBCORE_DIR}/xml"
        "${WEBCORE_DIR}/xml/parser"
        "${CMAKE_BINARY_DIR}/pal/derived/include"
        "${CMAKE_BINARY_DIR}/jsc/derived/include"
        "${CMAKE_BINARY_DIR}/jsc/derived"
        "${CMAKE_BINARY_DIR}/jsc/derived/inspector"
        "${CMAKE_BINARY_DIR}/wtf/derived"
        "${CMAKE_BINARY_DIR}/wtf/derived/include"
        "${WTF_SRC}"
        "${ICU_PPC_ROOT}/include"
        "${WEBCORE_DEPS_PPC_ROOT}/include"
        "${WEBCORE_DEPS_PPC_ROOT}/include/cairo"
        "${WEBCORE_DEPS_PPC_ROOT}/include/freetype2"
        "${WEBCORE_DEPS_PPC_ROOT}/include/harfbuzz"
        "${WEBCORE_DEPS_PPC_ROOT}/include/libxml2"
        "${CMAKE_SOURCE_DIR}/compat/os9/include"
    )

    add_library(os9net STATIC
        "${CMAKE_CURRENT_SOURCE_DIR}/os9/network/os9_net.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/os9/network/os9_blocklist.c"
    )
    target_include_directories(os9net PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/os9/network"
        "${WEBCORE_DEPS_PPC_ROOT}/include"
        "${CMAKE_SOURCE_DIR}/compat/os9/include"
    )
    target_compile_options(os9net PRIVATE -O2 -Wall -Wextra -Wno-unused-parameter)
    target_link_libraries(os9net PUBLIC os9compat)

    add_library(WebCore STATIC ${WEBCORE_SOURCES})
    add_dependencies(WebCore WTF PAL JSCGenerated WebCoreDerivedSources)
    target_compile_features(WebCore PUBLIC cxx_std_20)
    target_include_directories(WebCore
        PUBLIC
            ${WEBCORE_INCLUDE_DIRS}
    )
    target_compile_definitions(WebCore PRIVATE
        BUILDING_WITH_CMAKE=1
        BUILDING_WebCore=1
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
    target_compile_options(WebCore PRIVATE
        -std=gnu++20
        -Os
        -mminimal-toc
        -ffunction-sections
        -fdata-sections
        -ffp-contract=off
        -fno-strict-aliasing
        -fno-exceptions
        -fno-rtti
        -Wno-attributes
        -Wno-deprecated-declarations
        -Wno-invalid-offsetof
        -Wno-unused-parameter
        -Wno-unused-variable
        -Wno-unused-function
        -Wno-unknown-pragmas
        -Wno-missing-field-initializers
        -Wno-switch
        -Wno-sign-compare
        -Wno-class-memaccess
        -Wno-expansion-to-defined
        -Wno-dangling-reference
        -Wno-cpp
        -Wno-unused-but-set-variable
        -Wno-maybe-uninitialized
        -Wno-parentheses
        -Wno-reorder
        "SHELL:-include ${CMAKE_BINARY_DIR}/wtf/derived/cmakeconfig.h"
        "SHELL:-include ${CMAKE_SOURCE_DIR}/webcore/webcore_config.h"
    )
    target_link_libraries(WebCore INTERFACE PAL JavaScriptCore WTF os9net os9compat)

    list(LENGTH WEBCORE_IDL_ABS _idl_count)
    list(LENGTH WEBCORE_SOURCES _wc_tu_count)
    message(STATUS "Chromilla Stage 3B: WebCore enabled (${_idl_count} WebIDL files, ${_wc_tu_count} translation units)")
endif()
