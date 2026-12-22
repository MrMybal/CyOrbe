cmake_minimum_required(VERSION 3.24)

project(CyOrbe
    VERSION 0.5.0
    DESCRIPTION "Data-oriented C++20 Entity Component System and World Manager for Cyngine"
    LANGUAGES CXX C
)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/CyOrbeTracing.cmake")

# ------------------------------------------------------------------------------
# Build Options (validation opt-in, zero network downloads)
# ------------------------------------------------------------------------------
option(CYORBE_BUILD_CABI "Build CyOrbe::CAbi pure-C ABI target" ON)
option(CYORBE_BUILD_TESTS "Build CyOrbe regression and contract tests" OFF)
option(CYORBE_BUILD_MEASUREMENTS "Build CyOrbe benchmark suite" OFF)
option(CYORBE_BUILD_EXAMPLES "Build CyOrbe example applications" OFF)
option(CYORBE_SANITIZE_ADDRESS "Enable AddressSanitizer" OFF)
option(CYORBE_SANITIZE_UNDEFINED "Enable UndefinedBehaviorSanitizer (Clang/GCC)" OFF)
set(CYORBE_ENABLE_CYKIVE "AUTO" CACHE STRING "Enable CyOrbe::CyKive persistence target (AUTO|ON|OFF)")
set_property(CACHE CYORBE_ENABLE_CYKIVE PROPERTY STRINGS AUTO ON OFF)

# ------------------------------------------------------------------------------
# Cyngine's build conditions (docs/BuildManifest.md). The engine compiles CyOrbe's sources itself,
# with Clang 23 (clang-cl on Windows) and its own options; these two settings reproduce them so that
# the library is validated as the engine builds it (scripts/validate_cyngine.py).
# ------------------------------------------------------------------------------
option(CYORBE_CYNGINE_STRICT "Compile CyOrbe targets with the warning, floating-point and C runtime options of Cyngine (Clang only)" OFF)
set(CYORBE_CYNGINE_TIER "" CACHE STRING "Reproduce a Cyngine build tier: empty, Debug, Development, Test or Shipping (implies CYORBE_CYNGINE_STRICT)")
set_property(CACHE CYORBE_CYNGINE_TIER PROPERTY STRINGS "" Debug Development Test Shipping)
if(NOT CYORBE_CYNGINE_TIER STREQUAL "")
    if(NOT CYORBE_CYNGINE_TIER MATCHES "^(Debug|Development|Test|Shipping)$")
        message(FATAL_ERROR "CYORBE_CYNGINE_TIER must be empty, Debug, Development, Test or Shipping (got '${CYORBE_CYNGINE_TIER}')")
    endif()
    if(NOT PROJECT_IS_TOP_LEVEL)
        message(FATAL_ERROR "CYORBE_CYNGINE_TIER is for a standalone CyOrbe build only")
    endif()
    if(CYORBE_SANITIZE_ADDRESS OR CYORBE_SANITIZE_UNDEFINED)
        message(FATAL_ERROR "CYORBE_CYNGINE_TIER does not combine with the sanitizers")
    endif()
    set(CYORBE_CYNGINE_STRICT ON)
    # The tier alone decides optimisation and NDEBUG, whatever CMAKE_BUILD_TYPE says.
    foreach(_cfg IN ITEMS DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
        foreach(_lang IN ITEMS C CXX)
            set(CMAKE_${_lang}_FLAGS_${_cfg} "")
        endforeach()
        set(CMAKE_EXE_LINKER_FLAGS_${_cfg} "")
        set(CMAKE_SHARED_LINKER_FLAGS_${_cfg} "")
    endforeach()
endif()
if(CYORBE_CYNGINE_STRICT AND NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    message(FATAL_ERROR "CYORBE_CYNGINE_STRICT needs Clang (clang-cl on Windows), as Cyngine does (found ${CMAKE_CXX_COMPILER_ID})")
endif()
# Clang 23 reports __COUNTER__ (used by CyInsightLib's trace macros) under -Wpedantic.
include(CheckCXXCompilerFlag)
set(CYORBE_COUNTER_WARNING_OFF "")
if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    check_cxx_compiler_flag(-Wc2y-extensions CYORBE_HAS_WC2Y_EXTENSIONS)
    if(CYORBE_HAS_WC2Y_EXTENSIONS)
        set(CYORBE_COUNTER_WARNING_OFF -Wno-c2y-extensions)
    endif()
endif()

# ------------------------------------------------------------------------------
# CySokl: the foundation library. CySkalyr brings it; asked for here with the version CyOrbe is
# validated against, which CySkalyr 0.12.1 does not require.
# CySkalyr: the shared maths library of Cyngine.
# CySkalyr::CySkalyr propagates C++20, CySokl::CySokl and -ffp-contract=off (GCC / Clang).
# Static or shared is decided by the package found (scripts/deps.py picks it per preset).
# ------------------------------------------------------------------------------
find_package(CySokl 0.5.0 CONFIG REQUIRED)
find_package(CySkalyr 0.12.1 CONFIG REQUIRED)

# ------------------------------------------------------------------------------
# Detect optional CyKive early so compiler options stay 100% consistent across all targets.
# CyOrbe::CyKive is built only when CyKive also provides its CySkalyr adapter (the shared
# cykive::TypeSchema of the cyskalyr:: types): see cmake/CyKiveCySkalyrAdapter.cmake.
# ------------------------------------------------------------------------------
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/CyKiveCySkalyrAdapter.cmake")
set(CYORBE_WITH_CYKIVE OFF)
if(NOT CYORBE_ENABLE_CYKIVE STREQUAL "OFF" AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/persistence/WorldSerializer.cpp")
    # CyKive 0.6.0 or later (the release CyOrbe is validated against): its CySkalyr adapter, and the
    # delta encoding of the reference bytes of tests/data/format-0.5.
    if(CYORBE_ENABLE_CYKIVE STREQUAL "ON")
        find_package(CyKive 0.6.0 CONFIG REQUIRED)
    else()
        find_package(CyKive 0.6.0 CONFIG QUIET)
        if(NOT CyKive_FOUND AND CyKive_CONSIDERED_VERSIONS)
            message(WARNING "CyOrbe::CyKive is not built: it requires CyKive 0.6.0 or later, found ${CyKive_CONSIDERED_VERSIONS}.")
        endif()
    endif()
    if(CyKive_FOUND)
        cyorbe_find_cykive_cyskalyr_adapter(_cyorbe_adapter_usable _cyorbe_adapter_problem)
        if(_cyorbe_adapter_usable)
            set(CYORBE_WITH_CYKIVE ON)
            message(STATUS "CyOrbe::CyKive enabled with CyKive's CySkalyr adapter (${CYORBE_CYKIVE_ADAPTER_TARGET}, ${CYORBE_CYKIVE_ADAPTER_HEADER})")
        else()
            set(_cyorbe_adapter_message
                "CyOrbe::CyKive cannot be built: ${_cyorbe_adapter_problem}.\n"
                "CyOrbe's persistence (world documents, prefab assets and patches, sector files, replication, "
                "rollback) stores CySkalyr types through CyKive's CySkalyr adapter: ${CYORBE_CYKIVE_ADAPTER_EXPECTED}. "
                "Install CyKive 0.6.0 or later built with -DCYKIVE_WITH_CYSKALYR=ON, or configure with "
                "-DCYORBE_ENABLE_CYKIVE=OFF (Core and CAbi do not need CyKive).")
            string(JOIN "" _cyorbe_adapter_message ${_cyorbe_adapter_message})
            if(CYORBE_ENABLE_CYKIVE STREQUAL "ON")
                message(FATAL_ERROR "${_cyorbe_adapter_message}")
            else()
                message(WARNING "${_cyorbe_adapter_message}")
            endif()
        endif()
    endif()
endif()

# ------------------------------------------------------------------------------
# Compiler Flags Helper (strict warnings, NO /fp:fast, NO -ffast-math, NO -march=native)
# ------------------------------------------------------------------------------
function(cyorbe_apply_compile_options target_name)
    if(MSVC)
        target_compile_options(${target_name} PRIVATE
            /W4
            /permissive-
            /Zc:__cplusplus
            /utf-8
            /wd4324 # structure padded due to alignment specifier (expected for 64B alignas)
        )
        if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
            # clang-cl: no contraction, no fast-math. Clang 23 rejects /fp:precise next to
            # -ffp-contract=off (-Woverriding-option), and the pair says nothing more.
            target_compile_options(${target_name} PRIVATE /clang:-ffp-contract=off /clang:-fno-fast-math)
        else()
            target_compile_options(${target_name} PRIVATE /fp:precise)
        endif()
        if(CYORBE_SANITIZE_ADDRESS)
            target_compile_options(${target_name} PRIVATE /fsanitize=address /Zi)
            # Every library of an MSVC ASan process must agree on the STL container annotations: the
            # installed CyKive is not instrumented, and scripts/deps.py builds the ASan CySokl and
            # CySkalyr with the annotations off (MSVC_ASAN_DEFINES). Off here too, with or without CyKive.
            target_compile_definitions(${target_name} PRIVATE
                _DISABLE_VECTOR_ANNOTATION
                _DISABLE_STRING_ANNOTATION
            )
        endif()
    else()
        target_compile_options(${target_name} PRIVATE
            -Wall
            -Wextra
            -Wpedantic
            -fno-fast-math
        )
        if(CYORBE_SANITIZE_ADDRESS)
            target_compile_options(${target_name} PRIVATE -fsanitize=address -fno-omit-frame-pointer -g)
            target_link_options(${target_name} PRIVATE -fsanitize=address)
        endif()
        if(CYORBE_SANITIZE_UNDEFINED)
            target_compile_options(${target_name} PRIVATE -fsanitize=undefined -fno-omit-frame-pointer -g)
            target_link_options(${target_name} PRIVATE -fsanitize=undefined)
        endif()
    endif()
    if(CYORBE_COUNTER_WARNING_OFF)
        target_compile_options(${target_name} PRIVATE ${CYORBE_COUNTER_WARNING_OFF})
    endif()
    cyorbe_apply_cyngine_options(${target_name})
endfunction()

# cyorbe_apply_cyngine_options(<target>): Cyngine's options (CYORBE_CYNGINE_STRICT) and the
# optimisation and definitions of its tier (CYORBE_CYNGINE_TIER). C and C++ targets.
function(cyorbe_apply_cyngine_options target_name)
    if(NOT CYORBE_CYNGINE_STRICT)
        return()
    endif()
    get_target_property(_type ${target_name} TYPE)
    if(MSVC)
        target_compile_options(${target_name} PRIVATE /WX /Zi $<$<COMPILE_LANGUAGE:CXX>:/EHsc>)
        target_compile_definitions(${target_name} PRIVATE _ITERATOR_DEBUG_LEVEL=0)
        set_target_properties(${target_name} PROPERTIES MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
        if(_type STREQUAL "EXECUTABLE")
            target_link_options(${target_name} PRIVATE /DEBUG)
        endif()
    else()
        target_compile_options(${target_name} PRIVATE -Werror -g -fno-omit-frame-pointer
                               -ffp-contract=off -fno-fast-math)
        target_link_options(${target_name} PRIVATE -fuse-ld=lld)
        # Cyngine links libstdc++ into the executable; not when the shared trace runtime (another C++
        # shared library) shares the process: one copy of libstdc++ only.
        if(_type STREQUAL "EXECUTABLE" AND NOT CYORBE_TRACE)
            target_link_options(${target_name} PRIVATE -static-libstdc++ -static-libgcc)
        endif()
    endif()
    set_target_properties(${target_name} PROPERTIES POSITION_INDEPENDENT_CODE ON)

    if(CYORBE_CYNGINE_TIER STREQUAL "")
        return()
    endif()
    string(TOUPPER "${CYORBE_CYNGINE_TIER}" _tier)
    target_compile_definitions(${target_name} PRIVATE CYNGINE_BUILD_${_tier}=1)
    if(CYORBE_CYNGINE_TIER MATCHES "^(Debug|Development)$")
        target_compile_definitions(${target_name} PRIVATE CYNGINE_ASSERTS=1)
    else()
        target_compile_definitions(${target_name} PRIVATE CYNGINE_ASSERTS=0 NDEBUG)
    endif()
    if(CYORBE_CYNGINE_TIER STREQUAL "Debug")
        target_compile_options(${target_name} PRIVATE $<IF:$<BOOL:${MSVC}>,/Od,-O0>)
    elseif(CYORBE_CYNGINE_TIER STREQUAL "Shipping")
        # ThinLTO: the archiver must be llvm-lib / llvm-ar (the Cyngine toolchain file sets them).
        target_compile_options(${target_name} PRIVATE $<IF:$<BOOL:${MSVC}>,/clang:-O3,-O3> -flto=thin)
        if(NOT MSVC)
            target_link_options(${target_name} PRIVATE -flto=thin)
        endif()
    else()
        target_compile_options(${target_name} PRIVATE $<IF:$<BOOL:${MSVC}>,/O2,-O2>)
    endif()
endfunction()

# Copies the shared runtimes (CySokl and CySkalyr in the shared variant, the CyInsightLib trace
# runtime) beside the executables, so that tests, examples and measurements run from the build tree
# (Windows has no run path). One copy for all of them: a POST_BUILD copy per executable let parallel
# links write the same DLL at the same time ("Permission denied"). Every CyOrbe executable is built in
# the same directory, that of the first one registered. Does nothing with static packages.
function(cyorbe_copy_runtime_dlls target_name)
    if(NOT WIN32)
        return()
    endif()
    if(NOT TARGET cyorbe_deploy_runtime_dlls)
        set(_dlls "")
        foreach(_runtime IN ITEMS CySokl::CySokl CySkalyr::CySkalyr CyInsightLib::CyInsightLib)
            if(TARGET ${_runtime})
                get_target_property(_runtime_type ${_runtime} TYPE)
                if(_runtime_type STREQUAL "SHARED_LIBRARY")
                    list(APPEND _dlls "$<TARGET_FILE:${_runtime}>")
                endif()
            endif()
        endforeach()
        if(_dlls)
            # $<TARGET_FILE:...> makes the copy wait for a runtime built here (a fetched CyInsightLib);
            # $<TARGET_FILE_DIR:...> adds no dependency on the executable (CMP0112): no cycle.
            add_custom_target(cyorbe_deploy_runtime_dlls
                COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${target_name}>"
                COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_dlls} "$<TARGET_FILE_DIR:${target_name}>"
                VERBATIM)
        else()
            add_custom_target(cyorbe_deploy_runtime_dlls)
        endif()
    endif()
    add_dependencies(${target_name} cyorbe_deploy_runtime_dlls)
endfunction()

# ------------------------------------------------------------------------------
# CyOrbe::Core (static library; links CySkalyr::CySkalyr, which brings CySokl::CySokl)
# ------------------------------------------------------------------------------
set(CYORBE_CORE_SOURCES
    src/core/Version.cpp
    src/core/Entity.cpp
    src/core/Component.cpp
    src/core/JobSystem.cpp
    src/storage/Chunk.cpp
    src/storage/Archetype.cpp
    src/storage/Relations.cpp
    src/query/QueryCache.cpp
    src/query/Hierarchy.cpp
    src/schedule/Observer.cpp
    src/schedule/CommandBuffer.cpp
    src/schedule/Scheduler.cpp
    src/world/Prefab.cpp
    src/world/SectorManager.cpp
    src/world/World.cpp
)

add_library(CyOrbeCore STATIC ${CYORBE_CORE_SOURCES})
add_library(CyOrbe::Core ALIAS CyOrbeCore)

target_compile_features(CyOrbeCore PUBLIC cxx_std_20)
set_target_properties(CyOrbeCore PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
    EXPORT_NAME Core
    OUTPUT_NAME cyorbe_core
)

target_include_directories(CyOrbeCore
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

cyorbe_apply_compile_options(CyOrbeCore)
cyorbe_apply_tracing(CyOrbeCore)

target_link_libraries(CyOrbeCore PUBLIC CySkalyr::CySkalyr)

if(NOT WIN32 AND NOT ANDROID)
    find_package(Threads REQUIRED)
    target_link_libraries(CyOrbeCore PUBLIC Threads::Threads)
endif()

# ------------------------------------------------------------------------------
# CyOrbe::CAbi (pure C99/C11 ABI wrapper, opt-in, ON by default)
# ------------------------------------------------------------------------------
set(CYORBE_EXPORTED_TARGETS CyOrbeCore CyOrbe)

if(CYORBE_BUILD_CABI)
    add_library(CyOrbeCAbi STATIC src/c_api/cyorbe_c.cpp)
    add_library(CyOrbe::CAbi ALIAS CyOrbeCAbi)

    target_compile_features(CyOrbeCAbi PRIVATE cxx_std_20)
    set_target_properties(CyOrbeCAbi PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
        EXPORT_NAME CAbi
        OUTPUT_NAME cyorbe_cabi
    )

    target_include_directories(CyOrbeCAbi
        PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
            $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    )

    target_link_libraries(CyOrbeCAbi PRIVATE CyOrbe::Core)
    cyorbe_apply_compile_options(CyOrbeCAbi)
    cyorbe_apply_tracing(CyOrbeCAbi)
    list(APPEND CYORBE_EXPORTED_TARGETS CyOrbeCAbi)
endif()

# ------------------------------------------------------------------------------
# Optional CyOrbe::CyKive (only when CyKive is installed & persistence sources exist)
# ------------------------------------------------------------------------------
if(CYORBE_WITH_CYKIVE)
    set(CYORBE_CYKIVE_SOURCES
        src/persistence/WorldSerializer.cpp
        src/persistence/PrefabAsset.cpp
        src/persistence/SectorStreamer.cpp
        src/persistence/Replication.cpp
    )

    add_library(CyOrbeCyKive STATIC ${CYORBE_CYKIVE_SOURCES})
    add_library(CyOrbe::CyKive ALIAS CyOrbeCyKive)

    target_compile_features(CyOrbeCyKive PUBLIC cxx_std_20)
    set_target_properties(CyOrbeCyKive PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
        EXPORT_NAME CyKive
        OUTPUT_NAME cyorbe_cykive
    )

    target_include_directories(CyOrbeCyKive
        PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
            $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    )

    target_link_libraries(CyOrbeCyKive
        PUBLIC
            CyOrbe::Core
            CyKive::CyKive
            ${CYORBE_CYKIVE_ADAPTER_TARGET}
    )

    cyorbe_apply_compile_options(CyOrbeCyKive)
    cyorbe_apply_tracing(CyOrbeCyKive)
    list(APPEND CYORBE_EXPORTED_TARGETS CyOrbeCyKive)
endif()

# ------------------------------------------------------------------------------
# Umbrella Target: CyOrbe::CyOrbe
# ------------------------------------------------------------------------------
add_library(CyOrbe INTERFACE)
add_library(CyOrbe::CyOrbe ALIAS CyOrbe)
set_target_properties(CyOrbe PROPERTIES EXPORT_NAME CyOrbe)
target_link_libraries(CyOrbe INTERFACE CyOrbe::Core)
if(CYORBE_BUILD_CABI)
    target_link_libraries(CyOrbe INTERFACE CyOrbe::CAbi)
endif()
if(CYORBE_WITH_CYKIVE)
    target_link_libraries(CyOrbe INTERFACE CyOrbe::CyKive)
endif()

# ------------------------------------------------------------------------------
# Tests (opt-in)
# ------------------------------------------------------------------------------
if(CYORBE_BUILD_TESTS)
    enable_testing()

    add_executable(CyOrbeTracingTests tests/TracingRegression.cpp)
    target_link_libraries(CyOrbeTracingTests PRIVATE CyOrbe::CyOrbe)
    cyorbe_apply_compile_options(CyOrbeTracingTests)
    cyorbe_apply_tracing(CyOrbeTracingTests)
    target_compile_definitions(CyOrbeTracingTests PRIVATE
        CYORBE_TEST_CABI=$<BOOL:${CYORBE_BUILD_CABI}>
        CYORBE_TEST_CYKIVE=$<BOOL:${CYORBE_WITH_CYKIVE}>)
    if(CYORBE_TRACE)
        target_link_libraries(CyOrbeTracingTests PRIVATE CyInsightLib::Trace)
    endif()
    add_test(NAME CyOrbe.TracingRegression COMMAND CyOrbeTracingTests "${CMAKE_CURRENT_BINARY_DIR}/tracing-regression.cytrace")
    set_tests_properties(CyOrbe.TracingRegression PROPERTIES TIMEOUT 60)

    add_executable(CyOrbeContractsTests tests/Contracts.cpp)
    target_link_libraries(CyOrbeContractsTests PRIVATE CyOrbe::CyOrbe)
    cyorbe_apply_compile_options(CyOrbeContractsTests)
    add_test(NAME CyOrbe.Contracts COMMAND CyOrbeContractsTests)

    add_executable(CyOrbeArchetypeQueryTests tests/ArchetypeQueryRegression.cpp)
    target_link_libraries(CyOrbeArchetypeQueryTests PRIVATE CyOrbe::Core)
    cyorbe_apply_compile_options(CyOrbeArchetypeQueryTests)
    add_test(NAME CyOrbe.ArchetypeQueryRegression COMMAND CyOrbeArchetypeQueryTests)

    add_executable(CyOrbeRelationsPrefabTests tests/RelationsPrefabRegression.cpp)
    target_link_libraries(CyOrbeRelationsPrefabTests PRIVATE CyOrbe::Core)
    cyorbe_apply_compile_options(CyOrbeRelationsPrefabTests)
    add_test(NAME CyOrbe.RelationsPrefabRegression COMMAND CyOrbeRelationsPrefabTests)

    add_executable(CyOrbeSchedulerDeterminismTests tests/SchedulerDeterminismRegression.cpp)
    target_link_libraries(CyOrbeSchedulerDeterminismTests PRIVATE CyOrbe::Core)
    cyorbe_apply_compile_options(CyOrbeSchedulerDeterminismTests)
    add_test(NAME CyOrbe.SchedulerDeterminismRegression COMMAND CyOrbeSchedulerDeterminismTests)

    add_executable(CyOrbeCySkalyrLinkTests tests/CySkalyrLink.cpp)
    target_link_libraries(CyOrbeCySkalyrLinkTests PRIVATE CyOrbe::Core)
    cyorbe_apply_compile_options(CyOrbeCySkalyrLinkTests)
    add_test(NAME CyOrbe.CySkalyrLink COMMAND CyOrbeCySkalyrLinkTests)

    # Replaces the global operator new / delete to count what is left once everything is destroyed.
    add_executable(CyOrbeShutdownAllocationTests tests/ShutdownAllocationRegression.cpp)
    target_link_libraries(CyOrbeShutdownAllocationTests PRIVATE CyOrbe::Core)
    cyorbe_apply_compile_options(CyOrbeShutdownAllocationTests)
    add_test(NAME CyOrbe.ShutdownAllocationRegression COMMAND CyOrbeShutdownAllocationTests)

    add_executable(CyOrbeWorldSafetyTests tests/WorldSafetyRegression.cpp tests/WorldSafetySameName.cpp)
    target_link_libraries(CyOrbeWorldSafetyTests PRIVATE CyOrbe::Core)
    cyorbe_apply_compile_options(CyOrbeWorldSafetyTests)
    add_test(NAME CyOrbe.WorldSafetyRegression COMMAND CyOrbeWorldSafetyTests)
    # What must stop the program: one process each.
    foreach(_cyorbe_case IN ITEMS B10-add B10-same-size B10-command)
        add_test(NAME CyOrbe.Panic.${_cyorbe_case}
            COMMAND CyOrbeWorldSafetyTests --expect-panic ${_cyorbe_case} "two different types")
    endforeach()

    # A tag has no column: With<Tag> runs (the control), Read<Tag> and Write<Tag> must not compile.
    # The two refused variants are left out of the build; their tests build them and pass only
    # when the build stops on the static_assert of cyorbe/query/Query.h (its message, not any error).
    add_executable(CyOrbeTagColumnAccessTests tests/TagColumnAccess.cpp)
    target_link_libraries(CyOrbeTagColumnAccessTests PRIVATE CyOrbe::Core)
    cyorbe_apply_compile_options(CyOrbeTagColumnAccessTests)
    add_test(NAME CyOrbe.TagColumnAccess COMMAND CyOrbeTagColumnAccessTests)
    foreach(_cyorbe_access IN ITEMS Read Write)
        string(TOUPPER "${_cyorbe_access}" _cyorbe_access_upper)
        set(_cyorbe_rejected CyOrbeTagColumn${_cyorbe_access}Rejected)
        add_executable(${_cyorbe_rejected} EXCLUDE_FROM_ALL tests/TagColumnAccess.cpp)
        target_link_libraries(${_cyorbe_rejected} PRIVATE CyOrbe::Core)
        cyorbe_apply_compile_options(${_cyorbe_rejected})
        target_compile_definitions(${_cyorbe_rejected} PRIVATE CYORBE_EXPECT_TAG_${_cyorbe_access_upper}=1)
        add_test(NAME CyOrbe.TagColumn${_cyorbe_access}Rejected
                 COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}" --target ${_cyorbe_rejected} --config $<CONFIG>)
        set_tests_properties(CyOrbe.TagColumn${_cyorbe_access}Rejected PROPERTIES
            PASS_REGULAR_EXPRESSION "a tag \\(empty type\\) has no data"
            RUN_SERIAL TRUE
            TIMEOUT 300)
    endforeach()

    if(CYORBE_BUILD_CABI)
        add_executable(CyOrbeCAbiTests tests/CAbiRegression.c)
        target_link_libraries(CyOrbeCAbiTests PRIVATE CyOrbe::CAbi)
        set_target_properties(CyOrbeCAbiTests PROPERTIES
            C_STANDARD 11
            C_STANDARD_REQUIRED ON
            C_EXTENSIONS OFF
        )
        if(MSVC)
            target_compile_options(CyOrbeCAbiTests PRIVATE /W4 /utf-8)
            if(CYORBE_SANITIZE_ADDRESS)
                target_compile_options(CyOrbeCAbiTests PRIVATE /fsanitize=address /Zi)
            endif()
        else()
            target_compile_options(CyOrbeCAbiTests PRIVATE -Wall -Wextra -Wpedantic)
            if(CYORBE_SANITIZE_ADDRESS)
                target_compile_options(CyOrbeCAbiTests PRIVATE -fsanitize=address -fno-omit-frame-pointer -g)
                target_link_options(CyOrbeCAbiTests PRIVATE -fsanitize=address)
            endif()
        endif()
        cyorbe_apply_cyngine_options(CyOrbeCAbiTests)
        add_test(NAME CyOrbe.CAbiRegression COMMAND CyOrbeCAbiTests)
    endif()

    if(CYORBE_WITH_CYKIVE)
        add_executable(CyOrbeCyKivePersistenceTests tests/CyKivePersistenceRegression.cpp)
        target_link_libraries(CyOrbeCyKivePersistenceTests PRIVATE CyOrbe::CyKive)
        cyorbe_apply_compile_options(CyOrbeCyKivePersistenceTests)
        add_test(NAME CyOrbe.CyKivePersistenceRegression COMMAND CyOrbeCyKivePersistenceTests)

        add_executable(CyOrbeFormatVersionTests tests/FormatVersionRegression.cpp)
        target_link_libraries(CyOrbeFormatVersionTests PRIVATE CyOrbe::CyKive)
        cyorbe_apply_compile_options(CyOrbeFormatVersionTests)
        add_test(NAME CyOrbe.FormatVersionRegression COMMAND CyOrbeFormatVersionTests)

        add_executable(CyOrbeFormatBytesTests tests/FormatBytesRegression.cpp)
        target_link_libraries(CyOrbeFormatBytesTests PRIVATE CyOrbe::CyKive)
        target_compile_definitions(CyOrbeFormatBytesTests PRIVATE
            CYORBE_FORMAT_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
        cyorbe_apply_compile_options(CyOrbeFormatBytesTests)
        add_test(NAME CyOrbe.FormatBytesRegression COMMAND CyOrbeFormatBytesTests)

        add_executable(CyOrbePersistenceSafetyTests tests/PersistenceSafetyRegression.cpp)
        target_link_libraries(CyOrbePersistenceSafetyTests PRIVATE CyOrbe::CyKive)
        cyorbe_apply_compile_options(CyOrbePersistenceSafetyTests)
        add_test(NAME CyOrbe.PersistenceSafetyRegression COMMAND CyOrbePersistenceSafetyTests)
        add_test(NAME CyOrbe.Panic.B10-codec
            COMMAND CyOrbePersistenceSafetyTests --expect-panic B10-codec "saved under the same name")
    endif()
endif()

# ------------------------------------------------------------------------------
# Measurements / Benchmarks (opt-in)
# ------------------------------------------------------------------------------
if(CYORBE_BUILD_MEASUREMENTS)
    add_executable(CyOrbeMeasurements tests/Measurements.cpp)
    target_link_libraries(CyOrbeMeasurements PRIVATE CyOrbe::Core)
    if(CYORBE_WITH_CYKIVE)
        target_link_libraries(CyOrbeMeasurements PRIVATE CyOrbe::CyKive)
        target_compile_definitions(CyOrbeMeasurements PRIVATE CYORBE_HAS_CYKIVE=1)
    endif()
    cyorbe_apply_compile_options(CyOrbeMeasurements)
endif()

# ------------------------------------------------------------------------------
# Examples (opt-in)
# ------------------------------------------------------------------------------
if(CYORBE_BUILD_EXAMPLES)
    add_executable(CyOrbeExampleTrace examples/TraceCapture.cpp)
    target_link_libraries(CyOrbeExampleTrace PRIVATE CyOrbe::Core)
    cyorbe_apply_compile_options(CyOrbeExampleTrace)
    cyorbe_apply_tracing(CyOrbeExampleTrace)

    add_executable(CyOrbeExampleBasic examples/BasicArchetypeAndQueries.cpp)
    target_link_libraries(CyOrbeExampleBasic PRIVATE CyOrbe::Core)
    cyorbe_apply_compile_options(CyOrbeExampleBasic)

    add_executable(CyOrbeExampleScheduler examples/ParallelSchedulerAndHierarchy.cpp)
    target_link_libraries(CyOrbeExampleScheduler PRIVATE CyOrbe::Core)
    cyorbe_apply_compile_options(CyOrbeExampleScheduler)

    add_executable(CyOrbeExamplePrefabs examples/PrefabsAndSectorStreaming.cpp)
    target_link_libraries(CyOrbeExamplePrefabs PRIVATE CyOrbe::Core)
    cyorbe_apply_compile_options(CyOrbeExamplePrefabs)

    if(CYORBE_BUILD_CABI)
        add_executable(CyOrbeExampleCAbi examples/CAbiScriptingHost.cpp)
        target_link_libraries(CyOrbeExampleCAbi PRIVATE CyOrbe::CAbi)
        cyorbe_apply_compile_options(CyOrbeExampleCAbi)
    endif()
endif()

foreach(_cyorbe_exe IN ITEMS
        CyOrbeTracingTests CyOrbeExampleTrace
        CyOrbeContractsTests CyOrbeArchetypeQueryTests CyOrbeRelationsPrefabTests
        CyOrbeSchedulerDeterminismTests CyOrbeCySkalyrLinkTests CyOrbeShutdownAllocationTests CyOrbeWorldSafetyTests CyOrbeTagColumnAccessTests CyOrbeCAbiTests CyOrbeCyKivePersistenceTests
        CyOrbeFormatVersionTests CyOrbeFormatBytesTests CyOrbePersistenceSafetyTests
        CyOrbeMeasurements CyOrbeExampleBasic CyOrbeExampleScheduler CyOrbeExamplePrefabs CyOrbeExampleCAbi)
    if(TARGET ${_cyorbe_exe})
        cyorbe_copy_runtime_dlls(${_cyorbe_exe})
    endif()
endforeach()

# ------------------------------------------------------------------------------
# Install & Package Export
# ------------------------------------------------------------------------------
install(TARGETS ${CYORBE_EXPORTED_TARGETS}
    EXPORT CyOrbeTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

install(DIRECTORY include/cyorbe
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(EXPORT CyOrbeTargets
    FILE CyOrbeTargets.cmake
    NAMESPACE CyOrbe::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/CyOrbe
)

configure_package_config_file(
    cmake/CyOrbeConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/CyOrbeConfig.cmake"
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/CyOrbe
)

write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/CyOrbeConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)

install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/CyOrbeConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/CyOrbeConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/CyOrbe
)

# Ship the complete offline reader without its authoring workspace.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Documentation/Documentation.html")
    install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/Documentation/"
        DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/doc/CyOrbe/Documentation"
    )
endif()
