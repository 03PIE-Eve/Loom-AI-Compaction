/** @file scenario.hpp
 * @brief 由确定性的进程内网关驱动两个压缩入口，核对正式 Session 的重绑。
 */
#pragma once
#include <loom_ai/auto_compaction.hpp>
#include <QStringList>

namespace pilot {
namespace ai = loom_ai::ports;
inline constexpr auto moduleId = "org.loom.ai.compaction";
inline constexpr auto pluginId = "loom.ai.compaction";
inline constexpr auto oldVersion = "0.6.0", firstVersion = "0.6.1", nextVersion = "0.6.2";
inline constexpr FailureVersions failures{"0.6.3"};
inline constexpr auto oldPolicy = "restartOnly";
inline constexpr bool transfersState = false;

using Primary = ai::CompactionPort;
inline const ServiceKey primaryKey{ai::compactionKey};

/** @brief 固定结果和可控迟到应答，不传输任何网络数据。 */
struct Offline final : ai::GatewayPort {
    int requests = 0;
    bool hold = false;
    CancellationToken cancel;
    Promise<ai::GatewayReply> reply;

    /** @brief 使用与策略单测相同的内存路由。 */
    ai::ModelRoute current() const override { return {"fixture", "http://127.0.0.1:8000/v1/chat/completions", false, false, 1}; }
    /** @brief 请求可以停在网关内，测试方在取消后才提交迟到结果。 */
    Task<ai::GatewayReply> generate(ai::GatewayRequest input, std::function<void(QString)>) override
    {
        if (!input.summary) {
            CHECK(input.messages.size() == 1 && input.messages.front().text == "Original question");
            Promise<ai::GatewayReply> answer;
            answer.resolve(ai::GatewayReply{"Original answer", 12, 3});
            return answer.task();
        }
        ++requests;
        cancel = input.cancel;
        reply = Promise<ai::GatewayReply>();
        if (!hold) reply.resolve(ai::GatewayReply{R"({"summary":"Brief"})", 12, 3});
        return reply.task();
    }
    /** @brief 摘要请求本身固定低于预算。 */
    Task<ai::TokenBudget> measure(ai::GatewayRequest) override
    {
        Promise<ai::TokenBudget> result;
        result.resolve(ai::TokenBudget{1000, 4096});
        return result.task();
    }
};

/** @brief 替换策略期间保留上游网关和下游会话，验证新旧端口隔离。 */
struct Scenario {
    std::shared_ptr<Offline> gateway = std::make_shared<Offline>();
    std::optional<ServiceRef<ai::GatewayPort>> upstream;
    std::optional<ServiceRef<ai::AutoCompactionSessionPort>> session;
    QString obsoletePreview;

    /** @brief 先提供网关，保证首次打开和恢复工作区时依赖一致。 */
    void prepare(Kernel& kernel, bool)
    {
        mount(kernel, "test.compaction.offline", [value = gateway](Context ctx) {
            ctx.provide<ai::GatewayPort>(ai::gatewayKey, value).value();
            return completedTask();
        }, {ServiceOutput::of<ai::GatewayPort>(ai::gatewayKey)});
        upstream = kernel.services().find<ai::GatewayPort>(ai::gatewayKey).value();
    }

    /** @brief 保留正式 Session 最初发布的引用，用来识别意外重建。 */
    void attach(Kernel& kernel, bool integrated)
    {
        if (!integrated) return;
        until([&] {
            const auto found = kernel.services().find<ai::AutoCompactionSessionPort>({ai::autoCompactionSessionKey});
            if (found.hasValue()) session = found.value();
            return bool(session);
        }, "missing session");
    }

    /** @brief 两个端口都应被正式 Session 的独立订阅持有。 */
    std::vector<Expected> ports(bool integrated) const
    {
        return {{primaryKey, integrated ? 2u : 1u}, {{ai::measuredCompactionKey}, integrated ? 1u : 0u}};
    }

    /** @brief 通用探针检查主入口，额外要求带计量的自动入口同时失效。 */
    auto retirement(Kernel& kernel, bool) const
    {
        return checkRetired<ai::MeasuredCompactionPort>(kernel, {ai::measuredCompactionKey});
    }

    /** @brief 让正式会话保存原文，换版与回退后拒绝旧预览，重开核实原文和已应用的摘要。 */
    void verifyHistory(Kernel& kernel, const QString& phase)
    {
        using namespace ai;
        const auto conversation = kernel.services().find<SessionPort>(sessionKey).value();
        const auto summaries = kernel.services().find<SessionSummaryPort>({sessionSummaryKey}).value();
        SessionSnapshot view;
        SummarySnapshot summary;
        std::unique_ptr<SessionSubscription> observer, watch;
        conversation.withService([&](auto& port) {
            observer = port.subscribe([&](const auto& state) { view = state; });
        }).value();
        summaries.withService([&](auto& port) {
            watch = port.watch([&](const auto& state) { summary = state; });
        }).value();
        CHECK(observer && watch);
        until([&] { return summary.available; }, "session did not bind compaction");
        const auto route = gateway->current();
        if (phase == "first") {
            CHECK(view.sessions.isEmpty());
            completed(conversation.invoke([&](auto& port) {
                return port.submit({{}, "first-question", "Original question", route});
            }));
        } else if (phase == "reopen") {
            CHECK(view.sessions.size() == 1);
            const auto id = view.sessions.front().id;
            completed(conversation.invoke([&](auto& port) { return port.command({SessionAction::Select, id, {}}); }));
        }
        until([&] { return !view.busy && view.turns.size() == 1; }, "missing original turn");
        const auto id = view.selectedId;
        const auto end = view.turns.front().runId;
        const auto original = [&] {
            CHECK(!id.isEmpty() && view.selectedId == id && summary.sessionId == id);
            CHECK(view.turns.size() == 1 && view.turns.front().runId == end);
            CHECK(view.turns.front().prompt == "Original question" && view.turns.front().answer == "Original answer");
        };
        original();
        if (phase == "reopen") {
            CHECK(summary.activeText == "Brief");
        } else {
            const auto preview = [&] {
                completed(summaries.invoke([&](auto& port) { return port.preview(id, end, route); }));
                CHECK(summary.previewText == "Brief" && !summary.previewId.isEmpty());
                return summary.previewId;
            };
            if (!obsoletePreview.isEmpty()) {
                CHECK(!settled(summaries.invoke([&](auto& port) { return port.apply(id, obsoletePreview); }))->hasValue());
                CHECK(summary.activeText.isEmpty());
            }
            const auto fresh = preview();
            completed(summaries.invoke([&](auto& port) { return port.apply(id, fresh); }));
            CHECK(summary.activeText == "Brief" && summary.previewId.isEmpty());
            if (phase == "first" || phase == "next") {
                completed(summaries.invoke([&](auto& port) { return port.restore(id); }));
                CHECK(summary.activeText.isEmpty());
                obsoletePreview = preview();
            }
        }
        original();
        std::cout << "UPDATE sessionHistory=" << phase.toStdString() << " original=1 summary=1" << std::endl;
    }

    /** @brief 逐代完成手动预览、带计量的自动压缩和网关已收到取消后的迟到应答。 */
    void verify(Kernel& kernel, const char* phase, bool integrated)
    {
        CHECK(upstream->withService([&](auto& port) { CHECK(&port == gateway.get()); }).hasValue());
        if (integrated) CHECK(session->withService([](auto&) {}).hasValue());
        ai::CompactionInput input;
        input.route = gateway->current();
        input.turns = {{"first", "Earlier question", "Earlier answer"}, {"last", "New question", "New answer"}};
        const auto primary = kernel.services().find<Primary>(primaryKey).value();
        auto output = std::make_shared<ai::CompactionResult>();
        const int baseline = gateway->requests;
        completed(primary.invoke([&](auto& service) { return service.prepare(input, output); }));
        CHECK(output->text == "Brief" && output->covered == 2 && output->calls == 1);
        const auto automatic = kernel.services().find<ai::MeasuredCompactionPort>({ai::measuredCompactionKey}).value();
        input.automatic = true;
        input.question = "Current question";
        int measurements = 0;
        output = std::make_shared<ai::CompactionResult>();
        ai::MeasureQuestion measure = [&](int covered, QString summary, bool minimum, CancellationToken cancel,
                                          std::shared_ptr<ai::TokenBudget> budget) {
            CHECK(!cancel.isCancellationRequested());
            ++measurements;
            if (covered) CHECK(covered == 1 && summary == "Brief");
            *budget = ai::TokenBudget{minimum || covered ? 1000 : 4000, 4096};
            return completedTask();
        };
        completed(automatic.invoke([&](auto& service) { return service.prepareMeasured(input, measure, output); }));
        CHECK(measurements == 3 && output->covered == 1 && output->text == "Brief" && output->calls == 1);
        input.question.clear();
        input.automatic = false;
        CancellationSource stop;
        input.cancel = stop.token();
        gateway->hold = true;
        output = std::make_shared<ai::CompactionResult>();
        const auto pending = primary.invoke([&](auto& service) { return service.prepare(input, output); });
        until([&] { return gateway->requests == baseline + 3; }, "missing held request");
        stop.requestCancel();
        until([&] { return gateway->cancel.isCancellationRequested(); }, "cancellation not forwarded");
        gateway->hold = false;
        CHECK(gateway->reply.resolve(ai::GatewayReply{R"({"summary":"Late"})", 12, 3}));
        const auto cancelled = settled(pending);
        CHECK(!cancelled->hasValue() && cancelled->error().code == ErrorCode::OperationCancelled);
        CHECK(output->text.isEmpty() && !output->calls);
        if (integrated) verifyHistory(kernel, phase);
        std::cout << "UPDATE compaction=" << phase << " measured=3 cancelled=1 lateDiscarded=1" << std::endl;
    }
};
} // namespace pilot
