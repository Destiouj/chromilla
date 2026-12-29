# Stage 2: Build WebKitGTK 2.44.4 Source/JavaScriptCore (CLoop, JIT=OFF,
# Wasm=OFF, USE_SYSTEM_MALLOC=1) as static libJavaScriptCore.a for Classic Mac OS 9
# (PPC32 Big-Endian PEF, Retro68 GCC 16.1.0, C++20).

set(WEBKIT_ROOT "${CMAKE_SOURCE_DIR}/third_party/webkit/webkitgtk-2.44.4"
    CACHE PATH "Path to unpacked WebKitGTK 2.44.4 source tree")

if(TARGET WTF AND EXISTS "${WEBKIT_ROOT}/Source/JavaScriptCore/CMakeLists.txt")
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    find_program(RUBY_EXECUTABLE ruby REQUIRED)
    find_program(PERL_EXECUTABLE perl REQUIRED)

    set(JSC_SRC "${WEBKIT_ROOT}/Source/JavaScriptCore")
    set(WTF_SCRIPTS_DIR "${WEBKIT_ROOT}/Source/WTF/Scripts")
    set(JSC_DERIVED "${CMAKE_CURRENT_BINARY_DIR}/derived")
    set(JSC_SCRIPTS "${JSC_DERIVED}/Scripts")
    set(JSC_HDR_STAGE "${JSC_DERIVED}/include/JavaScriptCore")

    file(MAKE_DIRECTORY
        "${JSC_DERIVED}"
        "${JSC_DERIVED}/inspector"
        "${JSC_DERIVED}/runtime"
        "${JSC_DERIVED}/yarr"
        "${JSC_SCRIPTS}"
        "${JSC_HDR_STAGE}"
    )

    # Copy JSC generator scripts (flattened, matching upstream CMakeLists.txt)
    file(GLOB JSC_SCRIPT_SRCS
        "${JSC_SRC}/Scripts/*.pl"
        "${JSC_SRC}/Scripts/*.py"
        "${JSC_SRC}/Scripts/wkbuiltins/builtins*.py"
        "${JSC_SRC}/Scripts/wkbuiltins/wkbuiltins.py"
    )
    foreach(_f ${JSC_SCRIPT_SRCS})
        get_filename_component(_n "${_f}" NAME)
        configure_file("${_f}" "${JSC_SCRIPTS}/${_n}" COPYONLY)
    endforeach()

    # Stage public API headers under <JavaScriptCore/...>
    file(GLOB JSC_API_HDRS "${JSC_SRC}/API/*.h")
    foreach(_h ${JSC_API_HDRS})
        get_filename_component(_n "${_h}" NAME)
        configure_file("${_h}" "${JSC_HDR_STAGE}/${_n}" COPYONLY)
    endforeach()

    # 1. JSCBytecodeCacheVersion.cpp
    add_custom_command(
        OUTPUT "${JSC_DERIVED}/JSCBytecodeCacheVersion.cpp"
        COMMAND ${PERL_EXECUTABLE} -pe "s/CACHED_TYPES_CKSUM/__TIMESTAMP__/"
                "${JSC_SRC}/runtime/JSCBytecodeCacheVersion.cpp.in"
                > "${JSC_DERIVED}/JSCBytecodeCacheVersion.cpp"
        DEPENDS "${JSC_SRC}/runtime/JSCBytecodeCacheVersion.cpp.in"
        VERBATIM
    )

    # 2. Bytecodes.h, InitBytecodes.asm, BytecodeStructs.h, BytecodeIndices.h, etc.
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
        DEPENDS "${JSC_SRC}/bytecode/BytecodeList.rb" "${JSC_SRC}/wasm/wasm.json"
        VERBATIM
    )
    add_custom_target(JSC_Bytecodes DEPENDS ${JSC_BYTECODE_OUTS})

    # 3. WasmOps.h & WasmB3IRGeneratorInlines.h (headers needed even with Wasm OFF)
    add_custom_command(
        OUTPUT "${JSC_DERIVED}/WasmOps.h"
        COMMAND ${Python3_EXECUTABLE} "${JSC_SRC}/wasm/generateWasmOpsHeader.py"
            "${JSC_SRC}/wasm/wasm.json" "${JSC_DERIVED}/WasmOps.h"
        DEPENDS "${JSC_SRC}/wasm/wasm.json"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${JSC_DERIVED}/WasmB3IRGeneratorInlines.h"
        COMMAND ${Python3_EXECUTABLE} "${JSC_SRC}/wasm/generateWasmB3IRGeneratorInlinesHeader.py"
            "${JSC_SRC}/wasm/wasm.json" "${JSC_DERIVED}/WasmB3IRGeneratorInlines.h"
        DEPENDS "${JSC_SRC}/wasm/wasm.json"
        VERBATIM
    )

    # 4. AirOpcode.h & AirOpcodeGenerated.h
    add_custom_command(
        OUTPUT "${JSC_DERIVED}/AirOpcode.h" "${JSC_DERIVED}/AirOpcodeGenerated.h"
        COMMAND ${RUBY_EXECUTABLE} "${JSC_SRC}/b3/air/opcode_generator.rb"
            "${JSC_SRC}/b3/air/AirOpcode.opcodes"
        WORKING_DIRECTORY "${JSC_DERIVED}"
        DEPENDS "${JSC_SRC}/b3/air/AirOpcode.opcodes"
        VERBATIM
    )

    # 5. JSCBuiltins.h & JSCBuiltins.cpp
    set(JSC_BUILTINS_JS
        "${JSC_SRC}/builtins/AsyncFromSyncIteratorPrototype.js"
        "${JSC_SRC}/builtins/ArrayConstructor.js"
        "${JSC_SRC}/builtins/ArrayIteratorPrototype.js"
        "${JSC_SRC}/builtins/ArrayPrototype.js"
        "${JSC_SRC}/builtins/AsyncFunctionPrototype.js"
        "${JSC_SRC}/builtins/AsyncIteratorPrototype.js"
        "${JSC_SRC}/builtins/AsyncGeneratorPrototype.js"
        "${JSC_SRC}/builtins/FunctionPrototype.js"
        "${JSC_SRC}/builtins/GeneratorPrototype.js"
        "${JSC_SRC}/builtins/GlobalObject.js"
        "${JSC_SRC}/builtins/GlobalOperations.js"
        "${JSC_SRC}/builtins/InternalPromiseConstructor.js"
        "${JSC_SRC}/builtins/IteratorHelpers.js"
        "${JSC_SRC}/builtins/IteratorPrototype.js"
        "${JSC_SRC}/builtins/MapConstructor.js"
        "${JSC_SRC}/builtins/MapIteratorPrototype.js"
        "${JSC_SRC}/builtins/MapPrototype.js"
        "${JSC_SRC}/builtins/ModuleLoader.js"
        "${JSC_SRC}/builtins/NumberConstructor.js"
        "${JSC_SRC}/builtins/ObjectConstructor.js"
        "${JSC_SRC}/builtins/PromiseConstructor.js"
        "${JSC_SRC}/builtins/PromiseOperations.js"
        "${JSC_SRC}/builtins/PromisePrototype.js"
        "${JSC_SRC}/builtins/ProxyHelpers.js"
        "${JSC_SRC}/builtins/ReflectObject.js"
        "${JSC_SRC}/builtins/RegExpPrototype.js"
        "${JSC_SRC}/builtins/RegExpStringIteratorPrototype.js"
        "${JSC_SRC}/builtins/SetIteratorPrototype.js"
        "${JSC_SRC}/builtins/SetPrototype.js"
        "${JSC_SRC}/builtins/ShadowRealmPrototype.js"
        "${JSC_SRC}/builtins/StringConstructor.js"
        "${JSC_SRC}/builtins/StringIteratorPrototype.js"
        "${JSC_SRC}/builtins/StringPrototype.js"
        "${JSC_SRC}/builtins/TypedArrayConstructor.js"
        "${JSC_SRC}/builtins/TypedArrayPrototype.js"
        "${JSC_SRC}/builtins/WebAssembly.js"
        "${JSC_SRC}/inspector/InjectedScriptSource.js"
    )
    add_custom_command(
        OUTPUT "${JSC_DERIVED}/JSCBuiltins.cpp" "${JSC_DERIVED}/JSCBuiltins.h"
        COMMAND ${Python3_EXECUTABLE} "${JSC_SCRIPTS}/generate-js-builtins.py"
            --framework JavaScriptCore
            --output-directory "${JSC_DERIVED}"
            --combined ${JSC_BUILTINS_JS}
        DEPENDS ${JSC_BUILTINS_JS}
        VERBATIM
    )
    add_custom_target(JSC_Builtins DEPENDS "${JSC_DERIVED}/JSCBuiltins.h" "${JSC_DERIVED}/JSCBuiltins.cpp")

    # 6. Hash LUT headers (*.lut.h)
    set(JSC_LUT_SRCS
        runtime/ArrayConstructor.cpp runtime/AsyncFromSyncIteratorPrototype.cpp
        runtime/AsyncGeneratorPrototype.cpp runtime/BigIntConstructor.cpp
        runtime/BigIntPrototype.cpp runtime/BooleanPrototype.cpp
        runtime/DateConstructor.cpp runtime/DatePrototype.cpp
        runtime/ErrorPrototype.cpp runtime/GeneratorPrototype.cpp
        runtime/IntlCollatorConstructor.cpp runtime/IntlCollatorPrototype.cpp
        runtime/IntlDateTimeFormatConstructor.cpp runtime/IntlDateTimeFormatPrototype.cpp
        runtime/IntlDisplayNamesConstructor.cpp runtime/IntlDisplayNamesPrototype.cpp
        runtime/IntlDurationFormatConstructor.cpp runtime/IntlDurationFormatPrototype.cpp
        runtime/IntlListFormatConstructor.cpp runtime/IntlListFormatPrototype.cpp
        runtime/IntlLocalePrototype.cpp runtime/IntlNumberFormatConstructor.cpp
        runtime/IntlNumberFormatPrototype.cpp runtime/IntlObject.cpp
        runtime/IntlPluralRulesConstructor.cpp runtime/IntlPluralRulesPrototype.cpp
        runtime/IntlRelativeTimeFormatConstructor.cpp runtime/IntlRelativeTimeFormatPrototype.cpp
        runtime/IntlSegmentIteratorPrototype.cpp runtime/IntlSegmenterConstructor.cpp
        runtime/IntlSegmenterPrototype.cpp runtime/IntlSegmentsPrototype.cpp
        runtime/JSDataViewPrototype.cpp runtime/JSGlobalObject.cpp
        runtime/JSInternalPromiseConstructor.cpp runtime/JSONObject.cpp
        runtime/JSPromiseConstructor.cpp runtime/JSPromisePrototype.cpp
        runtime/MapConstructor.cpp runtime/MapPrototype.cpp
        runtime/NumberConstructor.cpp runtime/NumberPrototype.cpp
        runtime/ObjectConstructor.cpp runtime/ReflectObject.cpp
        runtime/RegExpConstructor.cpp runtime/RegExpPrototype.cpp
        runtime/RegExpStringIteratorPrototype.cpp runtime/SetPrototype.cpp
        runtime/ShadowRealmObject.cpp runtime/ShadowRealmPrototype.cpp
        runtime/StringConstructor.cpp runtime/StringPrototype.cpp
        runtime/SymbolConstructor.cpp runtime/SymbolPrototype.cpp
        runtime/TemporalCalendarConstructor.cpp runtime/TemporalCalendarPrototype.cpp
        runtime/TemporalDurationConstructor.cpp runtime/TemporalDurationPrototype.cpp
        runtime/TemporalInstantConstructor.cpp runtime/TemporalInstantPrototype.cpp
        runtime/TemporalNow.cpp runtime/TemporalObject.cpp
        runtime/TemporalPlainDateConstructor.cpp runtime/TemporalPlainDatePrototype.cpp
        runtime/TemporalPlainDateTimeConstructor.cpp runtime/TemporalPlainDateTimePrototype.cpp
        runtime/TemporalPlainTimeConstructor.cpp runtime/TemporalPlainTimePrototype.cpp
        runtime/TemporalTimeZoneConstructor.cpp runtime/TemporalTimeZonePrototype.cpp
        wasm/js/JSWebAssembly.cpp wasm/js/WebAssemblyArrayConstructor.cpp
        wasm/js/WebAssemblyArrayPrototype.cpp wasm/js/WebAssemblyCompileErrorConstructor.cpp
        wasm/js/WebAssemblyCompileErrorPrototype.cpp wasm/js/WebAssemblyExceptionConstructor.cpp
        wasm/js/WebAssemblyExceptionPrototype.cpp wasm/js/WebAssemblyGlobalConstructor.cpp
        wasm/js/WebAssemblyGlobalPrototype.cpp wasm/js/WebAssemblyInstanceConstructor.cpp
        wasm/js/WebAssemblyInstancePrototype.cpp wasm/js/WebAssemblyLinkErrorConstructor.cpp
        wasm/js/WebAssemblyLinkErrorPrototype.cpp wasm/js/WebAssemblyMemoryConstructor.cpp
        wasm/js/WebAssemblyMemoryPrototype.cpp wasm/js/WebAssemblyModuleConstructor.cpp
        wasm/js/WebAssemblyModulePrototype.cpp wasm/js/WebAssemblyRuntimeErrorConstructor.cpp
        wasm/js/WebAssemblyRuntimeErrorPrototype.cpp wasm/js/WebAssemblyStructConstructor.cpp
        wasm/js/WebAssemblyStructPrototype.cpp wasm/js/WebAssemblyTableConstructor.cpp
        wasm/js/WebAssemblyTablePrototype.cpp wasm/js/WebAssemblyTagConstructor.cpp
        wasm/js/WebAssemblyTagPrototype.cpp
    )
    set(JSC_LUT_HDRS "")
    foreach(_f ${JSC_LUT_SRCS})
        get_filename_component(_n "${_f}" NAME_WE)
        set(_out "${JSC_DERIVED}/${_n}.lut.h")
        add_custom_command(
            OUTPUT "${_out}"
            COMMAND ${PERL_EXECUTABLE} "${JSC_SRC}/create_hash_table" "${JSC_SRC}/${_f}" > "${_out}"
            DEPENDS "${JSC_SRC}/${_f}" "${JSC_SRC}/create_hash_table"
            VERBATIM
        )
        list(APPEND JSC_LUT_HDRS "${_out}")
    endforeach()

    # 7. Yarr tables & KeywordLookup.h
    add_custom_command(
        OUTPUT "${JSC_DERIVED}/yarr/RegExpJitTables.h"
        COMMAND ${Python3_EXECUTABLE} "${JSC_SRC}/yarr/create_regex_tables" "${JSC_DERIVED}/yarr/RegExpJitTables.h"
        DEPENDS "${JSC_SRC}/yarr/create_regex_tables"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${JSC_DERIVED}/yarr/UnicodePatternTables.h"
        COMMAND ${Python3_EXECUTABLE} "${JSC_SRC}/yarr/generateYarrUnicodePropertyTables.py"
            "${JSC_SRC}/ucd" "${JSC_DERIVED}/yarr/UnicodePatternTables.h"
        DEPENDS "${JSC_SRC}/yarr/generateYarrUnicodePropertyTables.py"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${JSC_DERIVED}/yarr/YarrCanonicalizeUnicode.cpp"
        COMMAND ${Python3_EXECUTABLE} "${JSC_SRC}/yarr/generateYarrCanonicalizeUnicode"
            "${JSC_SRC}/ucd/CaseFolding.txt" "${JSC_DERIVED}/yarr/YarrCanonicalizeUnicode.cpp"
        DEPENDS "${JSC_SRC}/ucd/CaseFolding.txt"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${JSC_DERIVED}/KeywordLookup.h"
        COMMAND ${Python3_EXECUTABLE} "${JSC_SRC}/KeywordLookupGenerator.py"
            "${JSC_SRC}/parser/Keywords.table" > "${JSC_DERIVED}/KeywordLookup.h"
        DEPENDS "${JSC_SRC}/parser/Keywords.table"
        VERBATIM
    )

    # 8. Inspector protocol bindings
    file(GLOB JSC_INSPECTOR_DOMAINS "${JSC_SRC}/inspector/protocol/*.json")
    add_custom_command(
        OUTPUT "${JSC_DERIVED}/CombinedDomains.json"
        COMMAND ${Python3_EXECUTABLE} "${JSC_SCRIPTS}/generate-combined-inspector-json.py"
            ${JSC_INSPECTOR_DOMAINS} "" > "${JSC_DERIVED}/CombinedDomains.json"
        DEPENDS ${JSC_INSPECTOR_DOMAINS}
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
        COMMAND ${Python3_EXECUTABLE} "${JSC_SRC}/inspector/scripts/generate-inspector-protocol-bindings.py"
            --outputDir "${JSC_DERIVED}/inspector"
            --framework JavaScriptCore
            "${JSC_DERIVED}/CombinedDomains.json"
        DEPENDS "${JSC_DERIVED}/CombinedDomains.json"
        VERBATIM
    )

    # Common include dirs & compile options shared by extractors and JavaScriptCore
    set(JSC_INCLUDE_DIRS
        "${JSC_DERIVED}"
        "${JSC_DERIVED}/include"
        "${JSC_DERIVED}/inspector"
        "${JSC_DERIVED}/runtime"
        "${JSC_DERIVED}/yarr"
        "${JSC_SRC}"
        "${JSC_SRC}/API"
        "${JSC_SRC}/assembler"
        "${JSC_SRC}/b3"
        "${JSC_SRC}/b3/air"
        "${JSC_SRC}/bindings"
        "${JSC_SRC}/builtins"
        "${JSC_SRC}/bytecode"
        "${JSC_SRC}/bytecompiler"
        "${JSC_SRC}/dfg"
        "${JSC_SRC}/disassembler"
        "${JSC_SRC}/disassembler/ARM64"
        "${JSC_SRC}/disassembler/udis86"
        "${JSC_SRC}/domjit"
        "${JSC_SRC}/ftl"
        "${JSC_SRC}/heap"
        "${JSC_SRC}/debugger"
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
    )

    set(JSC_COMPILE_DEFS
        BUILDING_JavaScriptCore=1
        STATICALLY_LINKED_WITH_JavaScriptCore=1
        ENABLE_C_LOOP=1
        ENABLE_JIT=0
        ENABLE_DFG_JIT=0
        ENABLE_FTL_JIT=0
        ENABLE_WEBASSEMBLY=0
        ENABLE_SAMPLING_PROFILER=0
        ENABLE_REMOTE_INSPECTOR=0
        HAVE_MACHINE_CONTEXT=0
    )

    set(JSC_COMPILE_OPTS
        -O2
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
        -Wno-dangling-reference
        -include "${CMAKE_BINARY_DIR}/wtf/derived/cmakeconfig.h"
    )

    # 9. CLoop LLInt pipeline: SettingsExtractor -> OffsetsExtractor -> LLIntAssembly.h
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
    target_include_directories(LLIntSettingsExtractor PRIVATE ${JSC_INCLUDE_DIRS})
    target_compile_definitions(LLIntSettingsExtractor PRIVATE ${JSC_COMPILE_DEFS})
    target_compile_options(LLIntSettingsExtractor PRIVATE ${JSC_COMPILE_OPTS})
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
        DEPENDS LLIntSettingsExtractor "${JSC_DERIVED}/InitBytecodes.asm" "${JSC_DERIVED}/InitWasm.asm"
                "${JSC_DERIVED}/AirOpcode.h" "${JSC_DERIVED}/WasmOps.h"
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
    target_include_directories(LLIntOffsetsExtractor PRIVATE ${JSC_INCLUDE_DIRS})
    target_compile_definitions(LLIntOffsetsExtractor PRIVATE ${JSC_COMPILE_DEFS})
    target_compile_options(LLIntOffsetsExtractor PRIVATE ${JSC_COMPILE_OPTS})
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
        COMMAND ${CMAKE_COMMAND} -E touch_nocreate "${JSC_DERIVED}/LLIntAssembly.h"
        WORKING_DIRECTORY "${JSC_DERIVED}"
        DEPENDS LLIntOffsetsExtractor "${JSC_DERIVED}/InitBytecodes.asm" "${JSC_DERIVED}/InitWasm.asm"
        VERBATIM
    )

    # Aggregate generated headers target
    add_custom_target(JSC_DerivedHeaders DEPENDS
        ${JSC_BYTECODE_OUTS}
        ${JSC_LUT_HDRS}
        ${JSC_INSPECTOR_OUTS}
        "${JSC_DERIVED}/WasmOps.h"
        "${JSC_DERIVED}/WasmB3IRGeneratorInlines.h"
        "${JSC_DERIVED}/AirOpcode.h"
        "${JSC_DERIVED}/AirOpcodeGenerated.h"
        "${JSC_DERIVED}/JSCBuiltins.h"
        "${JSC_DERIVED}/JSCBuiltins.cpp"
        "${JSC_DERIVED}/JSCBytecodeCacheVersion.cpp"
        "${JSC_DERIVED}/yarr/RegExpJitTables.h"
        "${JSC_DERIVED}/yarr/UnicodePatternTables.h"
        "${JSC_DERIVED}/yarr/YarrCanonicalizeUnicode.cpp"
        "${JSC_DERIVED}/KeywordLookup.h"
        "${JSC_DERIVED}/LLIntAssembly.h"
    )

    # 10. Generate unified source bundles from Sources.txt
    execute_process(
        COMMAND ${RUBY_EXECUTABLE} "${WTF_SCRIPTS_DIR}/generate-unified-source-bundles.rb"
            --derived-sources-path "${JSC_DERIVED}"
            --source-tree-path "${JSC_SRC}"
            "${JSC_SRC}/Sources.txt"
        RESULT_VARIABLE _gusb_rc
        OUTPUT_VARIABLE _gusb_out
    )
    if(NOT _gusb_rc EQUAL 0)
        message(FATAL_ERROR "generate-unified-source-bundles.rb failed (${_gusb_rc})")
    endif()

    set(JSC_ALL_SOURCES
        "${JSC_SRC}/llint/LowLevelInterpreter.cpp"
        "${JSC_SRC}/runtime/CachedTypes.cpp"
        "${JSC_DERIVED}/JSCBytecodeCacheVersion.cpp"
        "${JSC_DERIVED}/JSCBuiltins.cpp"
    )
    foreach(_entry IN LISTS _gusb_out)
        string(STRIP "${_entry}" _entry)
        if(_entry STREQUAL "")
            continue()
        endif()
        if(EXISTS "${_entry}")
            list(APPEND JSC_ALL_SOURCES "${_entry}")
        elseif(EXISTS "${JSC_SRC}/${_entry}")
            list(APPEND JSC_ALL_SOURCES "${JSC_SRC}/${_entry}")
        else()
            list(APPEND JSC_ALL_SOURCES "${JSC_DERIVED}/${_entry}")
        endif()
    endforeach()

    add_library(JavaScriptCore STATIC ${JSC_ALL_SOURCES})
    add_dependencies(JavaScriptCore JSC_DerivedHeaders)
    target_compile_features(JavaScriptCore PUBLIC cxx_std_20)
    target_include_directories(JavaScriptCore
        PUBLIC
            "${JSC_DERIVED}/include"
            "${JSC_DERIVED}"
        PRIVATE
            ${JSC_INCLUDE_DIRS}
    )
    target_compile_definitions(JavaScriptCore PUBLIC ${JSC_COMPILE_DEFS})
    target_compile_options(JavaScriptCore PRIVATE ${JSC_COMPILE_OPTS})
    target_link_libraries(JavaScriptCore PUBLIC WTF)
    message(STATUS "Chromilla Stage 2: JavaScriptCore CLoop target enabled")
else()
    message(STATUS "Chromilla Stage 2: WTF or WebKit not found; skipping JavaScriptCore")
endif()
