/** @file failure.cpp
 * @brief 仅供回退验收的激活实现。通过包、工厂和端口审阅后，在发布服务前确定性失败。
 */
#include "service.hpp"

/** @brief 保留可定位的业务故障，防止把损坏的包或加载失败误计为激活回退。 */
plugin_runtime::Task<void> loom_ai::activateCompaction(plugin_runtime::Context)
{
    using namespace plugin_runtime;
    return failedTask(makeError(ErrorCode::ActivationFailed, "fixture activation rejected"));
}
