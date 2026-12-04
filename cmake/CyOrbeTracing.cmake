# Instrument CyOrbe's implementation only. The host owns the tracing session.
option(CYORBE_TRACE "Enable CyInsightLib tracing in CyOrbe" OFF)

if(CYORBE_TRACE)
    # A parent application can provide the process-wide runtime before adding CyOrbe.
    if(NOT TARGET CyInsightLib::CyInsightLib)
        find_package(CyInsightLib 0.1.1 CONFIG QUIET)
    endif()
    if(NOT TARGET CyInsightLib::CyInsightLib)
        include(FetchContent)
        FetchContent_Declare(CyInsightLib
            GIT_REPOSITORY https://github.com/MrMybal/CyInsightLib.git
            GIT_TAG bc844721f2c1be0d037cc506be4f7d0d921329a4 # v0.1.1
            GIT_SUBMODULES ""
        )
        function(cyorbe_provide_trace_runtime)
            set(BUILD_SHARED_LIBS ON)
            set(CYINSIGHTLIB_ENABLED ON)
            set(CYINSIGHTLIB_BUILD_TESTS OFF)
            set(CYINSIGHTLIB_BUILD_EXAMPLE OFF)
            set(CYINSIGHTLIB_BUILD_BENCHMARK OFF)
            set(CYINSIGHTLIB_INSTALL OFF)
            FetchContent_MakeAvailable(CyInsightLib)
        endfunction()
        cyorbe_provide_trace_runtime()
    endif()
    get_target_property(_cyorbe_trace_type CyInsightLib::CyInsightLib TYPE)
    if(NOT _cyorbe_trace_type STREQUAL "SHARED_LIBRARY")
        message(FATAL_ERROR "CYORBE_TRACE requires one shared CyInsightLib runtime for the application and its modules.")
    endif()
endif()

function(cyorbe_apply_tracing target_name)
    target_include_directories(${target_name} PRIVATE "${PROJECT_SOURCE_DIR}/src")
    target_compile_definitions(${target_name} PRIVATE CYORBE_TRACE_ENABLED=$<BOOL:${CYORBE_TRACE}>)
    if(CYORBE_TRACE)
        # A fetched runtime is not part of CyOrbe's install/export set. The installed
        # package finds the host's runtime and restores this link in CyOrbeConfig.cmake.
        target_link_libraries(${target_name} PRIVATE "$<BUILD_INTERFACE:CyInsightLib::CyInsightLib>")
    endif()
endfunction()
