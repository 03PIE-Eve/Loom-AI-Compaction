# Loom AI Compaction

Compaction 0.6.2 是 LLM 1.6.x 的可选会话压缩策略插件。推荐 Loom 2.2.9，工作台契约 9。已加载的 0.6.0 首次升级后需重开工作台。从 0.6.1 更新到 0.6.2 时可在空闲且宿主审阅通过后原地换版，摘要与历史保留在 Session。

使用本机模型网关的 Token 计量和摘要生成能力，为手动预览或超预算的直接问答提供候选摘要。自动策略保留最新完整的一轮问答和当前问题。原始消息仍保存在会话插件中。

0.3.0 增加可选的 `MeasuredCompactionPort`。Session 可将资料和图片计入本轮预算，压缩策略只接收授权的问答文字。没有历史或只有一轮历史时也会检查预算，输入过大时会直接提示缩短问题。

可独立停用。未启用压缩时依然可以直接问答和恢复已有摘要。超预算时请缩短当前输入或新建会话。

## 构建

下方列出完整开发命令。本次契约 9 迁移暂缓 LLM 相关测试，待具备模型环境后复验。

在 MSVC x64 开发环境中分别将 `PLUGIN_RUNTIME_WORKBENCH_SDK`、`PLUGIN_RUNTIME_QT5152_ROOT`、`LOOM_AI_CONTRACTS` 指向已安装的 Workbench SDK 2.2.0（PluginRuntime 1.0.0）、Qt 5.15.2 和 LoomAiContracts 3.2.0。

```powershell
cmake --preset msvc-release
cmake --build --preset msvc-release
ctest --preset msvc-release
```

发布产物位于 `build/msvc-release`，包括 `loom_ai_compaction.pluginpkg` 和 `plugin-release.json`。实现范围见 [设计记录](docs/architecture.md)。
