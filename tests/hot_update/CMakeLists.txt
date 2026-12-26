# 正常换版直接加载发行候选。隔离故障包复用正式工厂，只替换业务激活。
plugin_runtime_add_qt_plugin(update_failed
    SOURCE "${PROJECT_SOURCE_DIR}/src/plugin.cpp"
    MODULE_ID org.loom.ai.compaction PLUGIN_ID loom.ai.compaction
    MODULE_VERSION "0.6.3")
set_target_properties(update_failed PROPERTIES
    ARCHIVE_OUTPUT_NAME update_failed
    OUTPUT_NAME loom_ai_compaction)
target_sources(update_failed PRIVATE failure.cpp)
target_include_directories(update_failed PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(update_failed PRIVATE LoomAi::Contracts)
plugin_runtime_add_extension_package(update_failed
    PACKAGE_JSON "${PROJECT_SOURCE_DIR}/package.json"
    README "${PROJECT_SOURCE_DIR}/README.md" CHANGELOG "${PROJECT_SOURCE_DIR}/CHANGELOG.md")
