# Stage 3B: Build WebKitGTK 2.44.4 Source/WebCore derived sources & libWebCore.a
# for Classic Mac OS 9 (PPC32 Big-Endian PEF, Cairo software rasterizer,
# FreeType + HarfBuzz, Open Transport + Mbed TLS, JSC CLoop).

if(TARGET PAL AND TARGET JavaScriptCore AND EXISTS "${WEBKIT_ROOT}/Source/WebCore/CMakeLists.txt")
    find_program(RUBY_EXECUTABLE ruby REQUIRED)
    find_program(PYTHON3_EXECUTABLE python3 REQUIRED)
    find_program(PERL_EXECUTABLE perl REQUIRED)
    find_program(GPERF_EXECUTABLE gperf REQUIRED)
    find_program(HOST_CXX_PREPROCESSOR NAMES g++ clang++ c++ REQUIRED)

    if(DEFINED ENV{WEBCORE_DEPS_PPC})
        set(WEBCORE_DEPS_PPC "$ENV{WEBCORE_DEPS_PPC}")
    else()
        set(WEBCORE_DEPS_PPC "$ENV{HOME}/.local/opt/webcore-deps-ppc")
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
            "${WEBCORE_DERIVED}/JSLocalDOMWindow.h"
            "${WEBCORE_DERIVED}/JSLocalDOMWindow.cpp"
            "${WEBCORE_DERIVED}/JSDocument.h"
            "${WEBCORE_DERIVED}/JSDocument.cpp"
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

    list(LENGTH WEBCORE_IDL_ABS _idl_count)
    message(STATUS "Chromilla Stage 3B: WebCoreDerivedSources enabled (${_idl_count} WebIDL files)")
endif()
