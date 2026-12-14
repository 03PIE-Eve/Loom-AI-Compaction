cmake_minimum_required(VERSION 3.21)
project(LoomAiCompaction VERSION 0.1.0 LANGUAGES CXX)
if(MSVC AND PLUGIN_RUNTIME_MSVC_SHOWINCLUDES_PREFIX)
    set(CMAKE_CL_SHOWINCLUDES_PREFIX "${PLUGIN_RUNTIME_MSVC_SHOWINCLUDES_PREFIX}")
endif()
find_package(PluginRuntime 0.4.0 EXACT CONFIG REQUIRED COMPONENTS QtPluginSdk)
find_package(LoomAiContracts 2.0 CONFIG REQUIRED)
find_package(Qt5 5.15.2 EXACT CONFIG REQUIRED COMPONENTS Core)
add_compile_options(/utf-8 /permissive-)
add_library(loom_ai_compaction_service STATIC src/service.cpp)
target_include_directories(loom_ai_compaction_service PUBLIC src)
target_link_libraries(loom_ai_compaction_service PUBLIC PluginRuntime::Qt LoomAi::Contracts)
plugin_runtime_add_qt_plugin(loom_ai_compaction SOURCE src/plugin.cpp
    MODULE_ID org.loom.ai.compaction PLUGIN_ID loom.ai.compaction MODULE_VERSION ${PROJECT_VERSION})
target_link_libraries(loom_ai_compaction PRIVATE loom_ai_compaction_service)
include("${PluginRuntime_DIR}/WorkbenchHostReleaseContract.cmake")
include("${PluginRuntime_DIR}/PluginRuntimeExtensionRelease.cmake")
set(package "${CMAKE_CURRENT_BINARY_DIR}/loom_ai_compaction.pluginpkg")
set(writer "${PluginRuntime_DIR}/WriteExtensionPackage.cmake")
add_custom_command(OUTPUT "${package}"
    COMMAND "${CMAKE_COMMAND}" "-DLIBRARY=$<TARGET_FILE:loom_ai_compaction>"
        "-DPACKAGE_JSON=${CMAKE_CURRENT_SOURCE_DIR}/package.json" "-DREADME=${CMAKE_CURRENT_SOURCE_DIR}/README.md"
        "-DWORKBENCH_VERSION=${WorkbenchHost_VERSION}" "-DWORKBENCH_CONTRACT=${WorkbenchHost_BUNDLE_CONTRACT}"
        "-DOUTPUT=${package}" -P "${writer}"
    DEPENDS loom_ai_compaction package.json README.md "${writer}" VERBATIM)
plugin_runtime_add_extension_release(loom_ai_compaction_package PACKAGE "${package}")
include(CTest)
if(BUILD_TESTING)
    add_executable(loom_ai_compaction_test tests/strategy.cpp)
    target_link_libraries(loom_ai_compaction_test PRIVATE loom_ai_compaction_service)
    add_test(NAME compaction.strategy COMMAND loom_ai_compaction_test)
endif()
