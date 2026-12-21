# A 来自常规发行构建。B 复用正式实现，C 仅替换激活入口。三个工厂声明相同的服务。
function(update_fixture target version)
    plugin_runtime_add_qt_plugin(${target}
        SOURCE "${PROJECT_SOURCE_DIR}/src/plugin.cpp"
        MODULE_ID org.loom.ai.compaction PLUGIN_ID loom.ai.compaction
        MODULE_VERSION "${version}")
    # 两个版本沿用同名 DLL，分开 MSVC 并行链接写入的导入库和导出文件。
    set_target_properties(${target} PROPERTIES
        ARCHIVE_OUTPUT_NAME "${target}"
        OUTPUT_NAME loom_ai_compaction)
    plugin_runtime_add_extension_package(${target}
        PACKAGE_JSON "${PROJECT_SOURCE_DIR}/package.json"
        README "${PROJECT_SOURCE_DIR}/README.md" CHANGELOG "${PROJECT_SOURCE_DIR}/CHANGELOG.md")
endfunction()

update_fixture(update_next 0.6.2)
target_link_libraries(update_next PRIVATE loom_ai_compaction_service)

update_fixture(update_failed 0.6.3)
target_sources(update_failed PRIVATE failure.cpp)
target_include_directories(update_failed PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(update_failed PRIVATE LoomAi::Contracts)
