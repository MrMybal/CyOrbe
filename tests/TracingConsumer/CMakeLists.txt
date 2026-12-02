cmake_minimum_required(VERSION 3.24)
project(CyOrbeTracingConsumer LANGUAGES CXX)
find_package(CyOrbe CONFIG REQUIRED)

add_library(TracingModule SHARED Module.cpp)
target_link_libraries(TracingModule PRIVATE CyOrbe::Core)
add_executable(TracingHost Host.cpp)
target_link_libraries(TracingHost PRIVATE TracingModule CyOrbe::Core)
target_compile_definitions(TracingHost PRIVATE CYORBE_TEST_TRACE=$<BOOL:${CYORBE_HAS_TRACE}>)
if(CYORBE_HAS_TRACE)
    target_link_libraries(TracingHost PRIVATE CyInsightLib::CyInsightLib)
endif()
if(WIN32)
    add_custom_command(TARGET TracingHost POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_RUNTIME_DLLS:TracingHost> $<TARGET_FILE_DIR:TracingHost>
        COMMAND_EXPAND_LISTS VERBATIM)
endif()
enable_testing()
add_test(NAME CyOrbe.InstalledTracingHost COMMAND TracingHost)
set_tests_properties(CyOrbe.InstalledTracingHost PROPERTIES TIMEOUT 60)
