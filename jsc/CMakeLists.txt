# Stage 2: Build WebKitGTK 2.44.4 Source/JavaScriptCore (CLoop, no JIT/Wasm)
# as static libJavaScriptCore.a for Classic Mac OS 9 (PPC32 Big-Endian PEF,
# Retro68 GCC 16.1.0, C++20, USE_SYSTEM_MALLOC=1).

option(CHROMILLA_BUILD_JSC "Build Stage 2 JavaScriptCore (CLoop) and JSCProbe" OFF)

if((CHROMILLA_BUILD_JSC OR CHROMILLA_BUILD_WEBCORE) AND TARGET WTF AND EXISTS "${WEBKIT_ROOT}/Source/JavaScriptCore/Sources.txt")
    find_program(RUBY_EXECUTABLE ruby REQUIRED)
    find_program(PYTHON3_EXECUTABLE python3 REQUIRED)
    find_program(PERL_EXECUTABLE perl REQUIRED)

    set(JSC_SRC "${WEBKIT_ROOT}/Source/JavaScriptCore")
    set(WTF_SRC "${WEBKIT_ROOT}/Source/WTF")
    set(JSC_DERIVED "${CMAKE_CURRENT_BINARY_DIR}/derived")
    set(JSC_SCRIPTS_DIR "${CMAKE_CURRENT_BINARY_DIR}/scripts")
    set(JSC_HDR_DIR "${JSC_DERIVED}/include/JavaScriptCore")

    file(MAKE_DIRECTORY
        "${JSC_DERIVED}"
        "${JSC_DERIVED}/yarr"
        "${JSC_DERIVED}/inspector"
        "${JSC_DERIVED}/runtime"
        "${JSC_DERIVED}/unified-sources"
        "${JSC_SCRIPTS_DIR}"
        "${JSC_HDR_DIR}"
    )

    # Flatten public & internal JSC headers into <JavaScriptCore/*.h>
    file(GLOB JSC_API_HEADERS "${JSC_SRC}/API/*.h")
    foreach(_hdr ${JSC_API_HEADERS})
        get_filename_component(_name "${_hdr}" NAME)
        execute_process(COMMAND "${CMAKE_COMMAND}" -E create_symlink "${_hdr}" "${JSC_HDR_DIR}/${_name}")
    endforeach()
    foreach(_sub inspector runtime heap bytecode interpreter llint parser yarr builtins debugger profiler tools wasm assembler b3 domjit jit dfg ftl)
        file(GLOB _sub_hdrs "${JSC_SRC}/${_sub}/*.h")
        foreach(_hdr ${_sub_hdrs})
            get_filename_component(_name "${_hdr}" NAME)
            if(NOT EXISTS "${JSC_HDR_DIR}/${_name}")
                execute_process(COMMAND "${CMAKE_COMMAND}" -E create_symlink "${_hdr}" "${JSC_HDR_DIR}/${_name}")
            endif()
        endforeach()
    endforeach()
    foreach(_sub inspector/agents inspector/augmentable inspector/remote wasm/js)
        file(GLOB _sub_hdrs "${JSC_SRC}/${_sub}/*.h")
        foreach(_hdr ${_sub_hdrs})
            get_filename_component(_name "${_hdr}" NAME)
            if(NOT EXISTS "${JSC_HDR_DIR}/${_name}")
                execute_process(COMMAND "${CMAKE_COMMAND}" -E create_symlink "${_hdr}" "${JSC_HDR_DIR}/${_name}")
            endif()
        endforeach()
    endforeach()
    # Symlink generated headers into <JavaScriptCore/*.h> as well
    foreach(_gen_hdr Bytecodes.h BytecodeStructs.h BytecodeIndices.h JSCBuiltins.h WasmOps.h AirOpcode.h AirOpcodeGenerated.h)
        execute_process(COMMAND "${CMAKE_COMMAND}" -E create_symlink
            "${JSC_DERIVED}/${_gen_hdr}" "${JSC_HDR_DIR}/${_gen_hdr}")
    endforeach()
    foreach(_gen_insp InspectorBackendDispatchers.h InspectorFrontendDispatchers.h InspectorProtocolObjects.h)
        execute_process(COMMAND "${CMAKE_COMMAND}" -E create_symlink
            "${JSC_DERIVED}/inspector/${_gen_insp}" "${JSC_HDR_DIR}/${_gen_insp}")
    endforeach()

    # Stage JSC Python/Perl generator scripts into flat JSC_SCRIPTS_DIR
    file(GLOB JSC_SCRIPT_FILES
        "${JSC_SRC}/Scripts/*.pl"
        "${JSC_SRC}/Scripts/*.py"
        "${JSC_SRC}/Scripts/wkbuiltins/builtins*.py"
        "${JSC_SRC}/Scripts/wkbuiltins/wkbuiltins.py"
    )
    foreach(_f ${JSC_SCRIPT_FILES})
        get_filename_component(_n "${_f}" NAME)
        configure_file("${_f}" "${JSC_SCRIPTS_DIR}/${_n}" COPYONLY)
    endforeach()

    set(JSC_ALL_GEN_DEPS)

    # 1. Bytecodes
    set(JSC_BYTECODE_OUTS
        "${JSC_DERIVED}/Bytecodes.h"
        "${JSC_DERIVED}/InitBytecodes.asm"
        "${JSC_DERIVED}/BytecodeStructs.h"
        "${JSC_DERIVED}/BytecodeIndices.h"
        "${JSC_DERIVED}/WasmLLIntGeneratorInlines.h"
        "${JSC_DERIVED}/InitWasm.asm"
        "${JSC_DERIVED}/BytecodeDumperGenerated.cpp"
    )
    add_custom_command(
        OUTPUT ${JSC_BYTECODE_OUTS}
        COMMAND ${RUBY_EXECUTABLE} "${JSC_SRC}/generator/main.rb"
            --bytecodes_h "${JSC_DERIVED}/Bytecodes.h"
            --init_bytecodes_asm "${JSC_DERIVED}/InitBytecodes.asm"
            --bytecode_structs_h "${JSC_DERIVED}/BytecodeStructs.h"
            --bytecode_indices_h "${JSC_DERIVED}/BytecodeIndices.h"
            "${JSC_SRC}/bytecode/BytecodeList.rb"
            --wasm_json "${JSC_SRC}/wasm/wasm.json"
            --wasm_llint_generator_h "${JSC_DERIVED}/WasmLLIntGeneratorInlines.h"
            --init_wasm_llint "${JSC_DERIVED}/InitWasm.asm"
            --bytecode_dumper "${JSC_DERIVED}/BytecodeDumperGenerated.cpp"
        DEPENDS "${JSC_SRC}/generator/main.rb" "${JSC_SRC}/bytecode/BytecodeList.rb" "${JSC_SRC}/wasm/wasm.json"
        VERBATIM
    )
    list(APPEND JSC_ALL_GEN_DEPS ${JSC_BYTECODE_OUTS})

    # 2. AirOpcode headers
    add_custom_command(
        OUTPUT "${JSC_DERIVED}/AirOpcode.h" "${JSC_DERIVED}/AirOpcodeGenerated.h"
        COMMAND ${RUBY_EXECUTABLE} "${JSC_SRC}/b3/air/opcode_generator.rb" "${JSC_SRC}/b3/air/AirOpcode.opcodes"
        WORKING_DIRECTORY "${JSC_DERIVED}"
        DEPENDS "${JSC_SRC}/b3/air/opcode_generator.rb" "${JSC_SRC}/b3/air/AirOpcode.opcodes"
        VERBATIM
    )
    list(APPEND JSC_ALL_GEN_DEPS "${JSC_DERIVED}/AirOpcode.h" "${JSC_DERIVED}/AirOpcodeGenerated.h")

    # 3. WasmOps.h & WasmB3IRGeneratorInlines.h (headers included even with ENABLE_WEBASSEMBLY=0)
    add_custom_command(
        OUTPUT "${JSC_DERIVED}/WasmOps.h"
        COMMAND ${PYTHON3_EXECUTABLE} "${JSC_SRC}/wasm/generateWasmOpsHeader.py" "${JSC_SRC}/wasm/wasm.json" "${JSC_DERIVED}/WasmOps.h"
        DEPENDS "${JSC_SRC}/wasm/generateWasmOpsHeader.py" "${JSC_SRC}/wasm/wasm.json"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${JSC_DERIVED}/WasmB3IRGeneratorInlines.h"
        COMMAND ${PYTHON3_EXECUTABLE} "${JSC_SRC}/wasm/generateWasmB3IRGeneratorInlinesHeader.py" "${JSC_SRC}/wasm/wasm.json" "${JSC_DERIVED}/WasmB3IRGeneratorInlines.h"
        DEPENDS "${JSC_SRC}/wasm/generateWasmB3IRGeneratorInlinesHeader.py" "${JSC_SRC}/wasm/wasm.json"
        VERBATIM
    )
    list(APPEND JSC_ALL_GEN_DEPS "${JSC_DERIVED}/WasmOps.h" "${JSC_DERIVED}/WasmB3IRGeneratorInlines.h")

    # 4. JSCBuiltins
    set(JSC_BUILTINS_JS
        ${JSC_SRC}/builtins/AsyncFromSyncIteratorPrototype.js
        ${JSC_SRC}/builtins/ArrayConstructor.js
        ${JSC_SRC}/builtins/ArrayIteratorPrototype.js
        ${JSC_SRC}/builtins/ArrayPrototype.js
        ${JSC_SRC}/builtins/AsyncFunctionPrototype.js
        ${JSC_SRC}/builtins/AsyncIteratorPrototype.js
        ${JSC_SRC}/builtins/AsyncGeneratorPrototype.js
        ${JSC_SRC}/builtins/FunctionPrototype.js
        ${JSC_SRC}/builtins/GeneratorPrototype.js
        ${JSC_SRC}/builtins/GlobalObject.js
        ${JSC_SRC}/builtins/GlobalOperations.js
        ${JSC_SRC}/builtins/InternalPromiseConstructor.js
        ${JSC_SRC}/builtins/IteratorHelpers.js
        ${JSC_SRC}/builtins/IteratorPrototype.js
        ${JSC_SRC}/builtins/MapConstructor.js
        ${JSC_SRC}/builtins/MapIteratorPrototype.js
        ${JSC_SRC}/builtins/MapPrototype.js
        ${JSC_SRC}/builtins/ModuleLoader.js
        ${JSC_SRC}/builtins/NumberConstructor.js
        ${JSC_SRC}/builtins/ObjectConstructor.js
        ${JSC_SRC}/builtins/PromiseConstructor.js
        ${JSC_SRC}/builtins/PromiseOperations.js
        ${JSC_SRC}/builtins/PromisePrototype.js
        ${JSC_SRC}/builtins/ProxyHelpers.js
        ${JSC_SRC}/builtins/ReflectObject.js
        ${JSC_SRC}/builtins/RegExpPrototype.js
        ${JSC_SRC}/builtins/RegExpStringIteratorPrototype.js
        ${JSC_SRC}/builtins/SetIteratorPrototype.js
        ${JSC_SRC}/builtins/SetPrototype.js
        ${JSC_SRC}/builtins/ShadowRealmPrototype.js
        ${JSC_SRC}/builtins/StringConstructor.js
        ${JSC_SRC}/builtins/StringIteratorPrototype.js
        ${JSC_SRC}/builtins/StringPrototype.js
        ${JSC_SRC}/builtins/TypedArrayConstructor.js
        ${JSC_SRC}/builtins/TypedArrayPrototype.js
        ${JSC_SRC}/builtins/WebAssembly.js
        ${JSC_SRC}/inspector/InjectedScriptSource.js
    )
    add_custom_command(
        OUTPUT "${JSC_DERIVED}/JSCBuiltins.cpp" "${JSC_DERIVED}/JSCBuiltins.h"
        COMMAND ${PYTHON3_EXECUTABLE} "${JSC_SCRIPTS_DIR}/generate-js-builtins.py"
            --framework JavaScriptCore
            --output-directory "${JSC_DERIVED}"
            --combined ${JSC_BUILTINS_JS}
        DEPENDS ${JSC_BUILTINS_JS} "${JSC_SCRIPTS_DIR}/generate-js-builtins.py"
        VERBATIM
    )
    list(APPEND JSC_ALL_GEN_DEPS "${JSC_DERIVED}/JSCBuiltins.cpp" "${JSC_DERIVED}/JSCBuiltins.h")

    # 5. JSCBytecodeCacheVersion.cpp
    add_custom_command(
        OUTPUT "${JSC_DERIVED}/JSCBytecodeCacheVersion.cpp"
        COMMAND ${PERL_EXECUTABLE} -pe "s/CACHED_TYPES_CKSUM/__TIMESTAMP__/" "${JSC_SRC}/runtime/JSCBytecodeCacheVersion.cpp.in" > "${JSC_DERIVED}/JSCBytecodeCacheVersion.cpp"
        DEPENDS "${JSC_SRC}/runtime/JSCBytecodeCacheVersion.cpp.in"
        VERBATIM
    )
    list(APPEND JSC_ALL_GEN_DEPS "${JSC_DERIVED}/JSCBytecodeCacheVersion.cpp")

    # 6. Hash LUT headers (*.lut.h + Lexer.lut.h)
    set(JSC_LUT_SRCS
        runtime/ArrayConstructor.cpp
        runtime/AsyncFromSyncIteratorPrototype.cpp
        runtime/AsyncGeneratorPrototype.cpp
        runtime/BigIntConstructor.cpp
        runtime/BigIntPrototype.cpp
        runtime/BooleanPrototype.cpp
        runtime/DateConstructor.cpp
        runtime/DatePrototype.cpp
        runtime/ErrorPrototype.cpp
        runtime/GeneratorPrototype.cpp
        runtime/IntlCollatorConstructor.cpp
        runtime/IntlCollatorPrototype.cpp
        runtime/IntlDateTimeFormatConstructor.cpp
        runtime/IntlDateTimeFormatPrototype.cpp
        runtime/IntlDisplayNamesConstructor.cpp
        runtime/IntlDisplayNamesPrototype.cpp
        runtime/IntlDurationFormatConstructor.cpp
        runtime/IntlDurationFormatPrototype.cpp
        runtime/IntlListFormatConstructor.cpp
        runtime/IntlListFormatPrototype.cpp
        runtime/IntlLocalePrototype.cpp
        runtime/IntlNumberFormatConstructor.cpp
        runtime/IntlNumberFormatPrototype.cpp
        runtime/IntlObject.cpp
        runtime/IntlPluralRulesConstructor.cpp
        runtime/IntlPluralRulesPrototype.cpp
        runtime/IntlRelativeTimeFormatConstructor.cpp
        runtime/IntlRelativeTimeFormatPrototype.cpp
        runtime/IntlSegmentIteratorPrototype.cpp
        runtime/IntlSegmenterConstructor.cpp
        runtime/IntlSegmenterPrototype.cpp
        runtime/IntlSegmentsPrototype.cpp
        runtime/JSDataViewPrototype.cpp
        runtime/JSGlobalObject.cpp
        runtime/JSInternalPromiseConstructor.cpp
        runtime/JSONObject.cpp
        runtime/JSPromiseConstructor.cpp
        runtime/JSPromisePrototype.cpp
        runtime/MapConstructor.cpp
        runtime/MapPrototype.cpp
        runtime/NumberConstructor.cpp
        runtime/NumberPrototype.cpp
        runtime/ObjectConstructor.cpp
        runtime/ReflectObject.cpp
        runtime/RegExpConstructor.cpp
        runtime/RegExpPrototype.cpp
        runtime/RegExpStringIteratorPrototype.cpp
        runtime/SetPrototype.cpp
        runtime/ShadowRealmObject.cpp
        runtime/ShadowRealmPrototype.cpp
        runtime/StringConstructor.cpp
        runtime/StringPrototype.cpp
        runtime/SymbolConstructor.cpp
        runtime/SymbolPrototype.cpp
        runtime/TemporalCalendarConstructor.cpp
        runtime/TemporalCalendarPrototype.cpp
        runtime/TemporalDurationConstructor.cpp
        runtime/TemporalDurationPrototype.cpp
        runtime/TemporalInstantConstructor.cpp
        runtime/TemporalInstantPrototype.cpp
        runtime/TemporalNow.cpp
        runtime/TemporalObject.cpp
        runtime/TemporalPlainDateConstructor.cpp
        runtime/TemporalPlainDatePrototype.cpp
        runtime/TemporalPlainDateTimeConstructor.cpp
        runtime/TemporalPlainDateTimePrototype.cpp
        runtime/TemporalPlainTimeConstructor.cpp
        runtime/TemporalPlainTimePrototype.cpp
        runtime/TemporalTimeZoneConstructor.cpp
        runtime/TemporalTimeZonePrototype.cpp
        wasm/js/JSWebAssembly.cpp
        wasm/js/WebAssemblyArrayConstructor.cpp
        wasm/js/WebAssemblyArrayPrototype.cpp
        wasm/js/WebAssemblyCompileErrorConstructor.cpp
        wasm/js/WebAssemblyCompileErrorPrototype.cpp
        wasm/js/WebAssemblyExceptionConstructor.cpp
        wasm/js/WebAssemblyExceptionPrototype.cpp
        wasm/js/WebAssemblyGlobalConstructor.cpp
        wasm/js/WebAssemblyGlobalPrototype.cpp
        wasm/js/WebAssemblyInstanceConstructor.cpp
        wasm/js/WebAssemblyInstancePrototype.cpp
        wasm/js/WebAssemblyLinkErrorConstructor.cpp
        wasm/js/WebAssemblyLinkErrorPrototype.cpp
        wasm/js/WebAssemblyMemoryConstructor.cpp
        wasm/js/WebAssemblyMemoryPrototype.cpp
        wasm/js/WebAssemblyModuleConstructor.cpp
        wasm/js/WebAssemblyModulePrototype.cpp
        wasm/js/WebAssemblyRuntimeErrorConstructor.cpp
        wasm/js/WebAssemblyRuntimeErrorPrototype.cpp
        wasm/js/WebAssemblyStructConstructor.cpp
        wasm/js/WebAssemblyStructPrototype.cpp
        wasm/js/WebAssemblyTableConstructor.cpp
        wasm/js/WebAssemblyTablePrototype.cpp
        wasm/js/WebAssemblyTagConstructor.cpp
        wasm/js/WebAssemblyTagPrototype.cpp
    )
    foreach(_lut ${JSC_LUT_SRCS})
        get_filename_component(_lut_name "${_lut}" NAME_WE)
        set(_lut_out "${JSC_DERIVED}/${_lut_name}.lut.h")
        add_custom_command(
            OUTPUT "${_lut_out}"
            COMMAND ${PERL_EXECUTABLE} "${JSC_SRC}/create_hash_table" "${JSC_SRC}/${_lut}" > "${_lut_out}"
            DEPENDS "${JSC_SRC}/create_hash_table" "${JSC_SRC}/${_lut}"
            VERBATIM
        )
        list(APPEND JSC_ALL_GEN_DEPS "${_lut_out}")
    endforeach()
    add_custom_command(
        OUTPUT "${JSC_DERIVED}/Lexer.lut.h"
        COMMAND ${PERL_EXECUTABLE} "${JSC_SRC}/create_hash_table" "${JSC_SRC}/parser/Keywords.table" > "${JSC_DERIVED}/Lexer.lut.h"
        DEPENDS "${JSC_SRC}/create_hash_table" "${JSC_SRC}/parser/Keywords.table"
        VERBATIM
    )
    list(APPEND JSC_ALL_GEN_DEPS "${JSC_DERIVED}/Lexer.lut.h")

    # 7. Yarr tables + KeywordLookup.h
    add_custom_command(
        OUTPUT "${JSC_DERIVED}/yarr/RegExpJitTables.h"
        COMMAND ${PYTHON3_EXECUTABLE} "${JSC_SRC}/yarr/create_regex_tables" "${JSC_DERIVED}/yarr/RegExpJitTables.h"
        DEPENDS "${JSC_SRC}/yarr/create_regex_tables"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${JSC_DERIVED}/yarr/UnicodePatternTables.h"
        COMMAND ${PYTHON3_EXECUTABLE} "${JSC_SRC}/yarr/generateYarrUnicodePropertyTables.py" "${JSC_SRC}/ucd" "${JSC_DERIVED}/yarr/UnicodePatternTables.h"
        DEPENDS "${JSC_SRC}/yarr/generateYarrUnicodePropertyTables.py" "${JSC_SRC}/ucd/UnicodeData.txt"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${JSC_DERIVED}/yarr/YarrCanonicalizeUnicode.cpp"
        COMMAND ${PYTHON3_EXECUTABLE} "${JSC_SRC}/yarr/generateYarrCanonicalizeUnicode" "${JSC_SRC}/ucd/CaseFolding.txt" "${JSC_DERIVED}/yarr/YarrCanonicalizeUnicode.cpp"
        DEPENDS "${JSC_SRC}/yarr/generateYarrCanonicalizeUnicode" "${JSC_SRC}/ucd/CaseFolding.txt"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${JSC_DERIVED}/KeywordLookup.h"
        COMMAND ${PYTHON3_EXECUTABLE} "${JSC_SRC}/KeywordLookupGenerator.py" "${JSC_SRC}/parser/Keywords.table" > "${JSC_DERIVED}/KeywordLookup.h"
        DEPENDS "${JSC_SRC}/KeywordLookupGenerator.py" "${JSC_SRC}/parser/Keywords.table"
        VERBATIM
    )
    list(APPEND JSC_ALL_GEN_DEPS
        "${JSC_DERIVED}/yarr/RegExpJitTables.h"
        "${JSC_DERIVED}/yarr/UnicodePatternTables.h"
        "${JSC_DERIVED}/yarr/YarrCanonicalizeUnicode.cpp"
        "${JSC_DERIVED}/KeywordLookup.h"
    )

    # 8. Inspector protocol bindings (referenced by JSGlobalObject & debugger)
    file(GLOB JSC_INSPECTOR_DOMAINS "${JSC_SRC}/inspector/protocol/*.json")
    add_custom_command(
        OUTPUT "${JSC_DERIVED}/CombinedDomains.json"
        COMMAND ${PYTHON3_EXECUTABLE} "${JSC_SCRIPTS_DIR}/generate-combined-inspector-json.py" ${JSC_INSPECTOR_DOMAINS} "" > "${JSC_DERIVED}/CombinedDomains.json"
        DEPENDS ${JSC_INSPECTOR_DOMAINS} "${JSC_SCRIPTS_DIR}/generate-combined-inspector-json.py"
        VERBATIM
    )
    set(JSC_INSPECTOR_OUTS
        "${JSC_DERIVED}/inspector/InspectorBackendDispatchers.cpp"
        "${JSC_DERIVED}/inspector/InspectorBackendDispatchers.h"
        "${JSC_DERIVED}/inspector/InspectorFrontendDispatchers.cpp"
        "${JSC_DERIVED}/inspector/InspectorFrontendDispatchers.h"
        "${JSC_DERIVED}/inspector/InspectorProtocolObjects.cpp"
        "${JSC_DERIVED}/inspector/InspectorProtocolObjects.h"
        "${JSC_DERIVED}/inspector/InspectorBackendCommands.js"
    )
    add_custom_command(
        OUTPUT ${JSC_INSPECTOR_OUTS}
        COMMAND ${PYTHON3_EXECUTABLE} "${JSC_SRC}/inspector/scripts/generate-inspector-protocol-bindings.py"
            --outputDir "${JSC_DERIVED}/inspector"
            --framework JavaScriptCore
            "${JSC_DERIVED}/CombinedDomains.json"
        DEPENDS "${JSC_DERIVED}/CombinedDomains.json"
        VERBATIM
    )
    list(APPEND JSC_ALL_GEN_DEPS ${JSC_INSPECTOR_OUTS})

    # Common JSC include dirs and compile flags
    # IMPORTANT: JSC_SRC MUST precede wtf/derived so #include "config.h" resolves
    # to Source/JavaScriptCore/config.h (defining JS_EXPORT_PRIVATE, TZoneMalloc, etc.)
    # rather than WTF's wtf/derived/config.h.
    set(JSC_INCLUDE_DIRS
        "${JSC_SRC}"
        "${JSC_DERIVED}/include"
        "${JSC_DERIVED}"
        "${JSC_DERIVED}/inspector"
        "${JSC_DERIVED}/runtime"
        "${JSC_DERIVED}/yarr"
        "${JSC_SRC}/API"
        "${JSC_SRC}/assembler"
        "${JSC_SRC}/b3"
        "${JSC_SRC}/b3/air"
        "${JSC_SRC}/bindings"
        "${JSC_SRC}/builtins"
        "${JSC_SRC}/bytecode"
        "${JSC_SRC}/bytecompiler"
        "${JSC_SRC}/debugger"
        "${JSC_SRC}/dfg"
        "${JSC_SRC}/disassembler"
        "${JSC_SRC}/domjit"
        "${JSC_SRC}/ftl"
        "${JSC_SRC}/fuzzilli"
        "${JSC_SRC}/heap"
        "${JSC_SRC}/inspector"
        "${JSC_SRC}/inspector/agents"
        "${JSC_SRC}/inspector/augmentable"
        "${JSC_SRC}/inspector/remote"
        "${JSC_SRC}/interpreter"
        "${JSC_SRC}/jit"
        "${JSC_SRC}/llint"
        "${JSC_SRC}/parser"
        "${JSC_SRC}/profiler"
        "${JSC_SRC}/runtime"
        "${JSC_SRC}/tools"
        "${JSC_SRC}/wasm"
        "${JSC_SRC}/wasm/js"
        "${JSC_SRC}/yarr"
        "${CMAKE_BINARY_DIR}/wtf/derived"
        "${CMAKE_BINARY_DIR}/wtf/derived/include"
        "${WTF_SRC}"
        "${ICU_PPC_ROOT}/include"
        "${CMAKE_SOURCE_DIR}/compat/os9/include"
    )

    set(JSC_EXTRACTOR_INC_FLAGS)
    foreach(_d ${JSC_INCLUDE_DIRS})
        list(APPEND JSC_EXTRACTOR_INC_FLAGS "-I${_d}")
    endforeach()

    set(JSC_COMMON_CXX_FLAGS
        -std=gnu++20
        -O2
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
        -DBUILDING_WITH_CMAKE=1
        -DBUILDING_JavaScriptCore=1
        -DHAVE_CONFIG_H=1
        -DSTATICALLY_LINKED_WITH_WTF=1
        -DSTATICALLY_LINKED_WITH_JavaScriptCore=1
        -DWTF_OS_MACOS9=1
        -DWTF_PLATFORM_MACOS9=1
        -DUSE_SYSTEM_MALLOC=1
        -DUSE_PTHREADS=1
        -DUSE_GENERIC_EVENT_LOOP=1
        -DU_STATIC_IMPLEMENTATION=1
        -D__STDC_FORMAT_MACROS=1
        -DNDEBUG=1
        -include "${CMAKE_BINARY_DIR}/wtf/derived/cmakeconfig.h"
    )

    # 9. LLInt CLoop offlineasm pipeline (cross-compiled PPC32 BE OBJECT targets!)
    add_custom_target(JSC_Bytecodes DEPENDS ${JSC_BYTECODE_OUTS})
    add_custom_target(JSC_Builtins DEPENDS "${JSC_DERIVED}/JSCBuiltins.h" "${JSC_DERIVED}/JSCBuiltins.cpp")

    add_custom_command(
        OUTPUT "${JSC_DERIVED}/LLIntDesiredSettings.h"
        COMMAND ${RUBY_EXECUTABLE} "${JSC_SRC}/offlineasm/generate_settings_extractor.rb"
            "-I${JSC_DERIVED}/"
            "${JSC_SRC}/llint/LowLevelInterpreter.asm"
            "${JSC_DERIVED}/LLIntDesiredSettings.h"
            C_LOOP
        DEPENDS "${JSC_DERIVED}/InitBytecodes.asm" "${JSC_DERIVED}/InitWasm.asm"
        VERBATIM
    )
    add_library(LLIntSettingsExtractor OBJECT
        "${JSC_SRC}/llint/LLIntSettingsExtractor.cpp"
        "${JSC_DERIVED}/LLIntDesiredSettings.h"
        "${JSC_DERIVED}/Bytecodes.h"
        "${JSC_DERIVED}/BytecodeStructs.h"
    )
    target_compile_features(LLIntSettingsExtractor PRIVATE cxx_std_20)
    target_include_directories(LLIntSettingsExtractor PRIVATE ${JSC_INCLUDE_DIRS})
    target_compile_options(LLIntSettingsExtractor PRIVATE ${JSC_COMMON_CXX_FLAGS})
    target_link_libraries(LLIntSettingsExtractor PRIVATE WTF)
    add_dependencies(LLIntSettingsExtractor JSC_Bytecodes)

    add_custom_command(
        OUTPUT "${JSC_DERIVED}/LLIntDesiredOffsets.h"
        COMMAND ${RUBY_EXECUTABLE} "${JSC_SRC}/offlineasm/generate_offset_extractor.rb"
            "-I${JSC_DERIVED}/"
            "${JSC_SRC}/llint/LowLevelInterpreter.asm"
            $<TARGET_OBJECTS:LLIntSettingsExtractor>
            "${JSC_DERIVED}/LLIntDesiredOffsets.h"
            C_LOOP normal
        DEPENDS LLIntSettingsExtractor "${JSC_DERIVED}/InitBytecodes.asm" "${JSC_DERIVED}/InitWasm.asm" "${JSC_DERIVED}/AirOpcode.h" "${JSC_DERIVED}/WasmOps.h"
        VERBATIM
    )
    add_library(LLIntOffsetsExtractor OBJECT
        "${JSC_SRC}/llint/LLIntOffsetsExtractor.cpp"
        "${JSC_DERIVED}/LLIntDesiredOffsets.h"
        "${JSC_DERIVED}/Bytecodes.h"
        "${JSC_DERIVED}/BytecodeStructs.h"
        "${JSC_DERIVED}/JSCBuiltins.h"
        "${JSC_DERIVED}/WasmOps.h"
        "${JSC_DERIVED}/AirOpcode.h"
    )
    target_compile_features(LLIntOffsetsExtractor PRIVATE cxx_std_20)
    target_include_directories(LLIntOffsetsExtractor PRIVATE ${JSC_INCLUDE_DIRS})
    target_compile_options(LLIntOffsetsExtractor PRIVATE ${JSC_COMMON_CXX_FLAGS})
    target_link_libraries(LLIntOffsetsExtractor PRIVATE WTF)
    add_dependencies(LLIntOffsetsExtractor JSC_Bytecodes JSC_Builtins)

    add_custom_command(
        OUTPUT "${JSC_DERIVED}/LLIntAssembly.h"
        COMMAND ${RUBY_EXECUTABLE} "${JSC_SRC}/offlineasm/asm.rb"
            "-I${JSC_DERIVED}/"
            "${JSC_SRC}/llint/LowLevelInterpreter.asm"
            $<TARGET_OBJECTS:LLIntOffsetsExtractor>
            "${JSC_DERIVED}/LLIntAssembly.h"
            normal
        COMMAND "${CMAKE_COMMAND}" -E touch_nocreate "${JSC_DERIVED}/LLIntAssembly.h"
        WORKING_DIRECTORY "${JSC_DERIVED}"
        DEPENDS LLIntOffsetsExtractor "${JSC_DERIVED}/InitBytecodes.asm" "${JSC_DERIVED}/InitWasm.asm"
        VERBATIM
    )

    add_custom_target(JSCGenerated ALL
        DEPENDS ${JSC_ALL_GEN_DEPS} "${JSC_DERIVED}/LLIntAssembly.h"
    )

    # 10. Generate unified source bundles from Sources.txt (1174 files -> ~150 bundles)
    execute_process(
        COMMAND ${RUBY_EXECUTABLE} "${WTF_SRC}/Scripts/generate-unified-source-bundles.rb"
            "--derived-sources-path" "${JSC_DERIVED}"
            "--source-tree-path" "${JSC_SRC}"
            "${JSC_SRC}/Sources.txt"
        OUTPUT_VARIABLE JSC_UNIFIED_RAW
        RESULT_VARIABLE JSC_UNIFIED_RC
    )
    if(NOT JSC_UNIFIED_RC EQUAL 0)
        message(FATAL_ERROR "generate-unified-source-bundles.rb failed with code ${JSC_UNIFIED_RC}")
    endif()

    set(JSC_SOURCES
        "${JSC_SRC}/runtime/CachedTypes.cpp"
        "${JSC_SRC}/llint/LowLevelInterpreter.cpp"
        "${JSC_DERIVED}/JSCBytecodeCacheVersion.cpp"
        "${JSC_DERIVED}/JSCBuiltins.cpp"
    )
    foreach(_src IN LISTS JSC_UNIFIED_RAW)
        string(STRIP "${_src}" _src)
        if(_src STREQUAL "")
            continue()
        endif()
        if(EXISTS "${_src}")
            list(APPEND JSC_SOURCES "${_src}")
        elseif(EXISTS "${JSC_SRC}/${_src}")
            list(APPEND JSC_SOURCES "${JSC_SRC}/${_src}")
        else()
            list(APPEND JSC_SOURCES "${JSC_DERIVED}/${_src}")
        endif()
    endforeach()

    add_library(JavaScriptCore STATIC ${JSC_SOURCES})
    add_dependencies(JavaScriptCore JSCGenerated)
    target_compile_features(JavaScriptCore PUBLIC cxx_std_20)
    target_include_directories(JavaScriptCore
        PUBLIC
            "${JSC_DERIVED}/include"
            "${JSC_DERIVED}"
        PRIVATE
            ${JSC_INCLUDE_DIRS}
    )
    target_compile_options(JavaScriptCore PRIVATE ${JSC_COMMON_CXX_FLAGS})
    if(CHROMILLA_BUILD_WEBCORE)
        target_compile_options(JavaScriptCore PRIVATE -Os -mminimal-toc -ffunction-sections -fdata-sections)
    endif()
    target_link_libraries(JavaScriptCore PUBLIC WTF os9compat)

    list(LENGTH JSC_SOURCES JSC_TU_COUNT)
    message(STATUS "Chromilla Stage 2: JavaScriptCore CLoop enabled (${JSC_TU_COUNT} translation units)")
endif()
