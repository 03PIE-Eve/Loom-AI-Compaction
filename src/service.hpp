/** @file service.hpp
 * @brief 让工厂和内存测试使用同一组网关与压缩端口声明。
 */
#pragma once
#include <loom_ai/auto_compaction.hpp>

namespace loom_ai {
/** @brief 网关由上游保管，缺席时等待服务出现。 */
inline std::vector<plugin_runtime::ServiceRequirement> compactionInputs()
{
    using namespace ports;
    return {plugin_runtime::ServiceRequirement::of<GatewayPort>({gatewayKey})};
}

/** @brief 手动和自动入口随同一代策略发布与退役。 */
inline std::vector<plugin_runtime::ServiceOutput> compactionOutputs()
{
    using namespace ports;
    return {plugin_runtime::ServiceOutput::of<CompactionPort>({compactionKey}),
            plugin_runtime::ServiceOutput::of<MeasuredCompactionPort>({measuredCompactionKey})};
}

/** @brief 建立只处理当次调用的策略。历史与摘要仍由 Session 保管。 */
plugin_runtime::Task<void> activateCompaction(plugin_runtime::Context context);
}
