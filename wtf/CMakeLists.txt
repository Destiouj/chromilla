# Stage 1B: Build WebKitGTK 2.44.4 Source/WTF as static libWTF.a for Mac OS 9
# (PPC32 Big-Endian PEF, Retro68 GCC 16.1.0, C++20, USE_SYSTEM_MALLOC=1).

set(WEBKIT_ROOT "${CMAKE_SOURCE_DIR}/third_party/webkit/webkitgtk-2.44.4"
    CACHE PATH "Path to unpacked WebKitGTK 2.44.4 source tree")
set(ICU_PPC_ROOT "$ENV{HOME}/.local/opt/icu-ppc"
    CACHE PATH "Path to cross-compiled ICU4C 74.2 PPC prefix")

if(EXISTS "${WEBKIT_ROOT}/Source/WTF/wtf/PlatformOS.h")
    set(WTF_SRC "${WEBKIT_ROOT}/Source/WTF")
    set(WTF_DIR "${WTF_SRC}/wtf")
    set(WTF_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/derived")
    file(MAKE_DIRECTORY "${WTF_GEN_DIR}")

    # Copy compat config header as cmakeconfig.h
    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmakeconfig.h"
                   "${WTF_GEN_DIR}/cmakeconfig.h" COPYONLY)

    # Create a tiny staging include tree for <wtf/...> headers (avoids touching WebKit tree)
    file(MAKE_DIRECTORY "${WTF_GEN_DIR}/include")
    execute_process(COMMAND "${CMAKE_COMMAND}" -E create_symlink
                    "${WTF_DIR}" "${WTF_GEN_DIR}/include/wtf")

    set(WTF_SOURCES
        ${WTF_DIR}/ASCIICType.cpp
        ${WTF_DIR}/ApproximateTime.cpp
        ${WTF_DIR}/Assertions.cpp
        ${WTF_DIR}/AutomaticThread.cpp
        ${WTF_DIR}/BitVector.cpp
        ${WTF_DIR}/BloomFilter.cpp
        ${WTF_DIR}/ClockType.cpp
        ${WTF_DIR}/CodePtr.cpp
        ${WTF_DIR}/CompilationThread.cpp
        ${WTF_DIR}/ConcurrentBuffer.cpp
        ${WTF_DIR}/ConcurrentPtrHashSet.cpp
        ${WTF_DIR}/CountingLock.cpp
        ${WTF_DIR}/CrossThreadCopier.cpp
        ${WTF_DIR}/CrossThreadTaskHandler.cpp
        ${WTF_DIR}/CryptographicUtilities.cpp
        ${WTF_DIR}/CryptographicallyRandomNumber.cpp
        ${WTF_DIR}/CurrentTime.cpp
        ${WTF_DIR}/DataLog.cpp
        ${WTF_DIR}/DateMath.cpp
        ${WTF_DIR}/DebugHeap.cpp
        ${WTF_DIR}/EmbeddedFixedVector.cpp
        ${WTF_DIR}/FastBitVector.cpp
        ${WTF_DIR}/FastFloat.cpp
        ${WTF_DIR}/FastMalloc.cpp
        ${WTF_DIR}/FilePrintStream.cpp
        ${WTF_DIR}/FileSystem.cpp
        ${WTF_DIR}/FunctionDispatcher.cpp
        ${WTF_DIR}/Gigacage.cpp
        ${WTF_DIR}/GlobalVersion.cpp
        ${WTF_DIR}/GregorianDateTime.cpp
        ${WTF_DIR}/HashTable.cpp
        ${WTF_DIR}/HexNumber.cpp
        ${WTF_DIR}/Int128.cpp
        ${WTF_DIR}/JSONValues.cpp
        ${WTF_DIR}/JSValueMalloc.cpp
        ${WTF_DIR}/Language.cpp
        ${WTF_DIR}/LikelyDenseUnsignedIntegerSet.cpp
        ${WTF_DIR}/Lock.cpp
        ${WTF_DIR}/LockedPrintStream.cpp
        ${WTF_DIR}/LogChannels.cpp
        ${WTF_DIR}/LogInitialization.cpp
        ${WTF_DIR}/Logger.cpp
        ${WTF_DIR}/Logging.cpp
        ${WTF_DIR}/MainThread.cpp
        ${WTF_DIR}/MediaTime.cpp
        ${WTF_DIR}/MemoryPressureHandler.cpp
        ${WTF_DIR}/MetaAllocator.cpp
        ${WTF_DIR}/MonotonicTime.cpp
        ${WTF_DIR}/NativePromise.cpp
        ${WTF_DIR}/NumberOfCores.cpp
        ${WTF_DIR}/OSRandomSource.cpp
        ${WTF_DIR}/ObjectIdentifier.cpp
        ${WTF_DIR}/PageBlock.cpp
        ${WTF_DIR}/ParallelHelperPool.cpp
        ${WTF_DIR}/ParallelJobsGeneric.cpp
        ${WTF_DIR}/ParkingLot.cpp
        ${WTF_DIR}/PrintStream.cpp
        ${WTF_DIR}/ProcessPrivilege.cpp
        ${WTF_DIR}/RAMSize.cpp
        ${WTF_DIR}/RandomDevice.cpp
        ${WTF_DIR}/ReadWriteLock.cpp
        ${WTF_DIR}/RefCounted.cpp
        ${WTF_DIR}/RefCountedLeakCounter.cpp
        ${WTF_DIR}/RunLoop.cpp
        ${WTF_DIR}/SHA1.cpp
        ${WTF_DIR}/SafeStrerror.cpp
        ${WTF_DIR}/Seconds.cpp
        ${WTF_DIR}/SegmentedVector.cpp
        ${WTF_DIR}/SixCharacterHash.cpp
        ${WTF_DIR}/SmallSet.cpp
        ${WTF_DIR}/StackBounds.cpp
        ${WTF_DIR}/StackCheck.cpp
        ${WTF_DIR}/StackPointer.cpp
        ${WTF_DIR}/StackStats.cpp
        ${WTF_DIR}/StackTrace.cpp
        ${WTF_DIR}/StringPrintStream.cpp
        ${WTF_DIR}/SuspendableWorkQueue.cpp
        ${WTF_DIR}/ThreadGroup.cpp
        ${WTF_DIR}/ThreadMessage.cpp
        ${WTF_DIR}/Threading.cpp
        ${WTF_DIR}/TimeWithDynamicClockType.cpp
        ${WTF_DIR}/TimingScope.cpp
        ${WTF_DIR}/URL.cpp
        ${WTF_DIR}/URLHelpers.cpp
        ${WTF_DIR}/URLParser.cpp
        ${WTF_DIR}/UUID.cpp
        ${WTF_DIR}/UniqueArray.cpp
        ${WTF_DIR}/Vector.cpp
        ${WTF_DIR}/WTFAssertions.cpp
        ${WTF_DIR}/WTFConfig.cpp
        ${WTF_DIR}/WTFProcess.cpp
        ${WTF_DIR}/WallTime.cpp
        ${WTF_DIR}/WeakPtr.cpp
        ${WTF_DIR}/WeakRandomNumber.cpp
        ${WTF_DIR}/WordLock.cpp
        ${WTF_DIR}/WorkQueue.cpp
        ${WTF_DIR}/WorkerPool.cpp
        ${WTF_DIR}/dtoa.cpp
        ${WTF_DIR}/dragonbox/dragonbox_to_chars.cpp
        ${WTF_DIR}/persistence/PersistentCoders.cpp
        ${WTF_DIR}/persistence/PersistentDecoder.cpp
        ${WTF_DIR}/persistence/PersistentEncoder.cpp
        ${WTF_DIR}/text/ASCIILiteral.cpp
        ${WTF_DIR}/text/AtomString.cpp
        ${WTF_DIR}/text/AtomStringImpl.cpp
        ${WTF_DIR}/text/AtomStringTable.cpp
        ${WTF_DIR}/text/Base64.cpp
        ${WTF_DIR}/text/CString.cpp
        ${WTF_DIR}/text/ExternalStringImpl.cpp
        ${WTF_DIR}/text/LineEnding.cpp
        ${WTF_DIR}/text/StringBuffer.cpp
        ${WTF_DIR}/text/StringBuilder.cpp
        ${WTF_DIR}/text/StringBuilderJSON.cpp
        ${WTF_DIR}/text/StringCommon.cpp
        ${WTF_DIR}/text/StringImpl.cpp
        ${WTF_DIR}/text/StringView.cpp
        ${WTF_DIR}/text/SymbolImpl.cpp
        ${WTF_DIR}/text/SymbolRegistry.cpp
        ${WTF_DIR}/text/TextBreakIterator.cpp
        ${WTF_DIR}/text/TextStream.cpp
        ${WTF_DIR}/text/WTFString.cpp
        ${WTF_DIR}/text/icu/UTextProvider.cpp
        ${WTF_DIR}/text/icu/UTextProviderLatin1.cpp
        ${WTF_DIR}/text/icu/UTextProviderUTF16.cpp
        ${WTF_DIR}/text/unix/TextBreakIteratorInternalICUUnix.cpp
        ${WTF_DIR}/threads/BinarySemaphore.cpp
        ${WTF_DIR}/unicode/CollatorDefault.cpp
        ${WTF_DIR}/unicode/UTF8Conversion.cpp
        ${WTF_DIR}/unicode/icu/CollatorICU.cpp
        ${WTF_DIR}/unicode/icu/ICUHelpers.cpp
        # Generic / POSIX backends (reusing compat/os9)
        ${WTF_DIR}/generic/MainThreadGeneric.cpp
        ${WTF_DIR}/generic/MemoryFootprintGeneric.cpp
        ${WTF_DIR}/generic/MemoryPressureHandlerGeneric.cpp
        ${WTF_DIR}/generic/RunLoopGeneric.cpp
        ${WTF_DIR}/generic/WorkQueueGeneric.cpp
        ${WTF_DIR}/posix/CPUTimePOSIX.cpp
        ${WTF_DIR}/posix/FileSystemPOSIX.cpp
        ${WTF_DIR}/posix/OSAllocatorPOSIX.cpp
        ${WTF_DIR}/posix/ThreadingPOSIX.cpp
        ${WTF_DIR}/unix/LanguageUnix.cpp
        ${WTF_DIR}/unix/LoggingUnix.cpp
        ${WTF_DIR}/unix/UniStdExtrasUnix.cpp
        # Classic Mac OS 9 platform glue (if needed)
        ${CMAKE_CURRENT_SOURCE_DIR}/os9_wtf_stubs.cpp
    )

    # dtoa double-conversion sources if present
    file(GLOB WTF_DTOA_SRCS "${WTF_DIR}/dtoa/*.cc")
    list(APPEND WTF_SOURCES ${WTF_DTOA_SRCS})

    add_library(WTF STATIC ${WTF_SOURCES})
    target_compile_features(WTF PUBLIC cxx_std_20)
    target_include_directories(WTF
        PUBLIC
            "${WTF_GEN_DIR}"
            "${WTF_GEN_DIR}/include"
            "${WTF_SRC}"
            "${ICU_PPC_ROOT}/include"
        PRIVATE
            "${WTF_DIR}"
            "${WTF_DIR}/text"
            "${WTF_DIR}/unicode"
            "${WTF_DIR}/dtoa"
            "${CMAKE_SOURCE_DIR}/compat/os9/include"
    )
    target_compile_definitions(WTF
        PRIVATE
            BUILDING_WTF=1
        PUBLIC
            BUILDING_WITH_CMAKE=1
            HAVE_CONFIG_H=1
            STATICALLY_LINKED_WITH_WTF=1
            WTF_OS_MACOS9=1
            WTF_PLATFORM_MACOS9=1
            USE_SYSTEM_MALLOC=1
            USE_PTHREADS=1
            USE_GENERIC_EVENT_LOOP=1
            U_STATIC_IMPLEMENTATION=1
            __STDC_FORMAT_MACROS=1
            NDEBUG=1
    )
    target_compile_options(WTF
        PRIVATE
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
            -include "${WTF_GEN_DIR}/cmakeconfig.h"
    )
    if(CHROMILLA_BUILD_WEBCORE)
        target_compile_options(WTF PRIVATE -Os -mminimal-toc -ffunction-sections -fdata-sections)
    endif()
    target_link_directories(WTF PUBLIC "${ICU_PPC_ROOT}/lib")
    target_link_libraries(WTF PUBLIC os9compat icui18n icuuc icudata)
    message(STATUS "Chromilla Stage 1B: WTF target enabled (${WEBKIT_ROOT})")
else()
    message(STATUS "Chromilla Stage 1B: WebKit source not found at ${WEBKIT_ROOT}; skipping WTF")
endif()
