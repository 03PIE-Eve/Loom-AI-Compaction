#include "service.hpp"
#include <plugin_runtime/kernel.hpp>
#include <plugin_runtime/qt/scheduler.hpp>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QQueue>
#include <iostream>
#include <optional>
#include <stdexcept>

namespace {
namespace pr = plugin_runtime;
using namespace loom_ai::ports;

void require(bool check, const char* reason)
{
    if (!check) throw std::runtime_error(reason);
}

template<typename F> void until(F ready, const char* reason)
{
    QElapsedTimer time;
    time.start();
    while (!ready() && time.elapsed() < 6000) QCoreApplication::processEvents();
    require(ready(), reason);
}

template<typename T> auto wait(const pr::Task<T>& task, bool expectSuccess = true)
{
    until([&] { return task.isReady(); }, "Task timed out");
    auto result = task.tryResult();
    if (!result->hasValue() && expectSuccess) throw std::runtime_error(result->error().message);
    require(result->hasValue() == expectSuccess, "Unexpected success");
    return result;
}

class Gateway final : public GatewayPort {
public:
    ModelRoute route{"fixture", "http://127.0.0.1:8000/v1/chat/completions", false, false, 1};
    QVector<GatewayRequest> requests, measurements;
    QQueue<TokenBudget> costs;
    QString response = R"({"summary":"Brief"})";
    bool hold = false;
    pr::Promise<GatewayReply> reply;

    ModelRoute current() const override { return route; }
    pr::Task<GatewayReply> generate(GatewayRequest request, std::function<void(QString)>) override
    {
        requests.append(std::move(request));
        reply = pr::Promise<GatewayReply>();
        if (!hold) reply.resolve(GatewayReply{response, 12, 3});
        return reply.task();
    }
    pr::Task<TokenBudget> measure(GatewayRequest request) override
    {
        measurements.append(std::move(request));
        pr::Promise<TokenBudget> done;
        done.resolve(costs.isEmpty() ? TokenBudget{} : costs.dequeue());
        return done.task();
    }
};

void verifyMeasured()
{
    pr::Kernel kernel(std::make_shared<pr::qt::QtScheduler>());
    auto runtime = kernel.registerPlugin("compaction", loom_ai::activateCompaction,
                                         loom_ai::compactionInputs(), loom_ai::compactionOutputs()).value();
    auto instance = kernel.mount(runtime).value();
    until([&] { return instance.snapshot().value().state == pr::InstanceState::Pending; },
          "Root did not wait for gateway");
    auto lookup = [&] { return kernel.services().find<MeasuredCompactionPort>({measuredCompactionKey}); };
    require(!lookup().hasValue(), "Measured strategy active without gateway");
    auto gateway = std::make_shared<Gateway>();
    auto publisher = kernel.services().stage<GatewayPort>({gatewayKey}, gateway).value();
    require(publisher.publish().hasValue(), "Gateway publication failed");
    wait(instance.whenActiveAfter());
    until([&] { return lookup().hasValue(); }, "Measured strategy did not activate");

    CompactionInput input;
    input.route = gateway->current();
    input.automatic = true;
    input.question = "Current question";
    std::shared_ptr<CompactionResult> output;
    auto prepare = [&](MeasureQuestion measure) {
        output = std::make_shared<CompactionResult>();
        return lookup().value().invoke([&, measure = std::move(measure)](MeasuredCompactionPort& port) {
            return port.prepareMeasured(input, measure, output);
        });
    };
    struct Scope { int covered; QString summary; bool minimum; };
    QVector<Scope> scopes;
    QQueue<TokenBudget> costs;
    MeasureQuestion measure = [&](int covered, QString summary, bool minimum, pr::CancellationToken cancel,
                                  std::shared_ptr<TokenBudget> budget) {
        require(!cancel.isCancellationRequested(), "Cancelled callback entered");
        scopes.append({covered, summary, minimum});
        if (costs.isEmpty()) return pr::failedTask(pr::makeError(pr::ErrorCode::ConfigIo, "Measurement failed"));
        *budget = costs.dequeue();
        return pr::completedTask();
    };
    wait(prepare({}), false);
    input.automatic = false;
    input.turns = {{"one", "Question", "Answer"}};
    input.question.clear();
    wait(prepare(measure), false);
    input.automatic = true;
    wait(prepare(measure), false);
    input.question = "Current question";
    input.turns.clear();
    require(scopes.isEmpty(), "Invalid measured scope was evaluated");
    auto original = kernel.services().find<CompactionPort>({compactionKey}).value();
    wait(original.invoke([&](CompactionPort& port) { return port.prepare(input, output); }), false);
    for (int count : {0, 1}) {
        if (count) input.turns.append({"last", "Last question", "Last answer"});
        for (int cost : {3072, 3073}) {
            scopes.clear();
            costs.enqueue({cost, 4096});
            wait(prepare(measure), cost == 3072);
            require(scopes.size() == 1 && !scopes[0].minimum && !scopes[0].covered && scopes[0].summary.isEmpty()
                    && output->text.isEmpty() && !output->calls, "Short context measured incorrectly");
        }
    }
    require(gateway->measurements.isEmpty() && gateway->requests.isEmpty(), "Short context reached summarizer");

    input.turns.prepend({"middle", "Middle question", "Middle answer"});
    input.turns.prepend({"earlier", "Earlier question", "Earlier answer"});
    input.turns.prepend({"old", "Old question", "Old answer"});
    input.covered = 1;
    input.activeText = "Existing";
    costs.enqueue({1000, 4096});
    wait(prepare(measure));
    require(!output->covered && output->text.isEmpty(), "Unchanged input replaced existing summary");
    for (TokenBudget minimum : {TokenBudget{3072, 4096}, TokenBudget{100, 8192}, TokenBudget{}}) {
        scopes.clear();
        costs.enqueue({4000, 4096});
        costs.enqueue(minimum);
        wait(prepare(measure), false);
        require(scopes.size() == 2 && scopes.last().minimum && !scopes.last().covered && scopes.last().summary.isEmpty()
                && gateway->measurements.isEmpty() && gateway->requests.isEmpty(), "Invalid minimum generated a summary");
    }

    scopes.clear();
    for (int cost : {4000, 1000, 3500, 1800}) costs.enqueue({cost, 4096});
    for (int cost : {2000, 3300, 2100}) gateway->costs.enqueue({cost, 4096});
    wait(prepare(measure));
    require(output->covered == 3 && output->text == "Brief" && output->calls == 2 && output->inputTokens == 24
            && scopes.size() == 4 && !scopes[0].minimum && scopes[0].covered == 1 && scopes[0].summary == "Existing"
            && scopes[1].minimum && !scopes[1].covered && scopes[1].summary.isEmpty()
            && !scopes[2].minimum && scopes[2].covered == 2 && scopes[2].summary == "Brief"
            && !scopes[3].minimum && scopes[3].covered == 3 && scopes[3].summary == "Brief",
            "Measured multi-pass scope lost");
    require(gateway->measurements.size() == 3 && gateway->requests.size() == 2, "Unexpected direct gateway calls");
    for (const auto& request : gateway->measurements + gateway->requests) {
        require(request.summary && !request.image && request.materials.isEmpty() && request.materialIds.isEmpty()
                && request.messages.size() == 2 && !request.messages[1].text.contains("Current question")
                && !request.messages[1].text.contains("Last question") && !request.messages[1].text.contains("Old question"),
                "Question or protected history leaked to summarizer");
    }

    // Even after successful generation, a failed final measurement must not publish a result.
    costs.enqueue({4000, 4096});
    costs.enqueue({1000, 4096});
    gateway->costs.enqueue({2000, 4096});
    gateway->costs.enqueue({2100, 4096});
    require(wait(prepare(measure), false)->error().code == pr::ErrorCode::ConfigIo && !output->calls
            && output->text.isEmpty() && gateway->requests.size() == 3, "Final measurement failure lost");
    int calls = 0;
    auto throwing = [&](int, QString, bool, pr::CancellationToken, std::shared_ptr<TokenBudget> budget) -> pr::Task<void> {
        if (++calls == 2) throw std::runtime_error("test callback");
        *budget = {4000, 4096};
        return pr::completedTask();
    };
    require(wait(prepare(throwing), false)->error().code == pr::ErrorCode::CallbackFailed && calls == 2,
            "Thrown callback left a pending job");

    for (bool retire : {false, true}) {
        pr::Promise<void> held;
        pr::CancellationSource stop;
        input.cancel = stop.token();
        std::optional<pr::CancellationToken> token;
        auto pending = prepare([&](int, QString, bool, pr::CancellationToken cancel, std::shared_ptr<TokenBudget> budget) {
            token = cancel;
            *budget = {500, 4096};
            return held.task();
        });
        until([&] { return token.has_value(); }, "Callback not entered");
        std::optional<pr::Task<pr::CleanupReport>> stopped;
        if (retire) stopped = instance.stop();
        else stop.requestCancel();
        until([&] { return token->isCancellationRequested(); }, "Pending measurement did not receive cancellation");
        require(!pending.isReady(), "Measurement lease released too early");
        held.resolve();
        wait(pending, false);
        if (stopped) wait(*stopped);
        require(!output->calls && output->text.isEmpty(), "Cancelled measurement published a result");
    }
    require(!lookup().hasValue() && publisher.retire().hasValue(), "Measured strategy still active");
    require(wait(kernel.close())->value().quiescent, "Measured jobs not drained");
}

void verify()
{
    pr::Kernel kernel(std::make_shared<pr::qt::QtScheduler>());
    auto runtime = kernel.registerPlugin("compaction", loom_ai::activateCompaction,
                                         loom_ai::compactionInputs(), loom_ai::compactionOutputs()).value();
    auto instance = kernel.mount(runtime).value();
    auto gateway = std::make_shared<Gateway>();
    until([&] { return instance.snapshot().value().state == pr::InstanceState::Pending; },
          "Root did not wait for gateway");
    auto lookup = [&] { return kernel.services().find<CompactionPort>({compactionKey}); };
    require(!lookup().hasValue(), "Strategy active without gateway");
    auto publisher = kernel.services().stage<GatewayPort>({gatewayKey}, gateway).value();
    require(publisher.publish().hasValue(), "Gateway publication failed");
    wait(instance.whenActiveAfter());
    until([&] { return lookup().hasValue(); }, "Strategy did not activate");
    CompactionInput input;
    input.route = gateway->current();
    input.turns = {{"turn-1", "Earlier question", "Earlier answer"},
                   {"turn-2", "Newest question", "Newest answer"}};
    std::shared_ptr<CompactionResult> output;
    auto prepare = [&] {
        output = std::make_shared<CompactionResult>();
        return lookup().value().invoke([&](CompactionPort& port) { return port.prepare(input, output); });
    };
    wait(prepare());
    require(output->text == "Brief" && output->covered == 2 && output->calls == 1 &&
            output->reportedCalls == 1 && output->inputTokens == 12 && output->outputTokens == 3, "Manual summary lost");
    require(gateway->requests.size() == 1 && gateway->requests[0].summary &&
            gateway->requests[0].messages[1].text.contains("Newest answer") &&
            !gateway->requests[0].messages[1].text.contains("turn-1"), "Wrong manual scope");

    const auto valid = gateway->response;
    for (const QString& invalid : QStringList{R"({"summary":"a","summary":"b"})", R"({"summary":3})",
                                             R"({"summary":"a","other":0})", "bad", R"({"summary":"\u0000"})",
                                             QString("{\"summary\":\"") + QString(80, 'x') + "\"}"}) {
        gateway->response = invalid;
        wait(prepare(), false);
        require(output->text.isEmpty(), "Malformed summary escaped");
    }
    gateway->response = valid;
    input.automatic = true;
    input.question = "Current question";
    gateway->requests.clear();
    gateway->costs.enqueue({250, 4096});
    wait(prepare());
    require(gateway->requests.isEmpty() && output->text.isEmpty(), "Short context triggered generation");

    gateway->costs.enqueue({4000, 4096});
    gateway->costs.enqueue({3072, 4096});
    wait(prepare(), false);
    require(gateway->requests.isEmpty() && output->text.isEmpty(), "Oversize last turn triggered generation");

    gateway->costs.enqueue({4000, 4096});
    gateway->costs.enqueue({1000, 4096});
    gateway->costs.enqueue({2000, 4096});
    gateway->costs.enqueue({1200, 4096});
    wait(prepare());
    require(gateway->requests.size() == 1 && output->text == "Brief" && output->covered == 1, "Auto summary failed");
    require(!gateway->requests[0].messages[1].text.contains("Newest question") &&
            !gateway->requests[0].messages[1].text.contains("Current question"), "Newest turn disclosed to summarizer");
    const auto final = gateway->measurements.last();
    require(!final.summary && final.messages.size() == 4 && final.messages[0].text.contains("Brief") &&
            final.messages[1].text == "Newest question" && final.messages[2].text == "Newest answer" &&
            final.messages[3].text == input.question, "Final input measured incorrectly");
    gateway->costs.enqueue({4000, 4096});
    gateway->costs.enqueue({1200, 8192});
    wait(prepare(), false);
    require(output->text.isEmpty() && gateway->requests.size() == 1, "Budget change ignored");

    gateway->costs.enqueue({4000, 4096});
    gateway->costs.enqueue({1000, 4096});
    gateway->costs.enqueue({2000, 4096});
    gateway->costs.enqueue({4001, 4096});
    wait(prepare(), false);
    require(output->text.isEmpty(), "Non-decreasing token count accepted");
    input.turns.insert(1, {"middle", "Middle question", "Middle answer"});
    for (const int cost : {4000, 1000, 2000, 3300, 3500, 2100, 1800}) gateway->costs.enqueue({cost, 4096});
    wait(prepare());
    require(output->covered == 2 && output->calls == 2 && output->inputTokens == 24 && output->outputTokens == 6 &&
            gateway->requests.last().messages[1].text.contains("previous_summary") &&
            gateway->requests.last().messages[1].text.contains("Middle question") &&
            !gateway->requests.last().messages[1].text.contains("Earlier question"), "Multi-pass summary lost scope");
    input.turns.remove(1);
    input.turns[1].runId = input.turns[0].runId;
    wait(prepare(), false);
    input.turns.removeLast();
    input.automatic = false;
    input.question.clear();
    gateway->hold = true;
    pr::CancellationSource stop;
    input.cancel = stop.token();
    auto requests = gateway->requests.size();
    auto pending = prepare();
    until([&] { return gateway->requests.size() == requests + 1; }, "Missing pending request");
    stop.requestCancel();
    until([&] { return gateway->requests.last().cancel.isCancellationRequested(); }, "Cancellation not forwarded");
    gateway->reply.resolve(GatewayReply{valid});
    wait(pending, false);
    require(output->text.isEmpty(), "Late result escaped cancellation");
    input.cancel = {};
    requests = gateway->requests.size();
    auto retiring = prepare();
    until([&] { return gateway->requests.size() == requests + 1; }, "Missing retirement request");
    auto stopped = instance.stop();
    until([&] { return gateway->requests.last().cancel.isCancellationRequested(); }, "Retirement did not cancel generation");
    gateway->reply.resolve(GatewayReply{valid});
    wait(retiring, false);
    wait(stopped);
    require(publisher.retire().hasValue(), "Provider retirement failed");
    require(wait(kernel.close())->value().quiescent, "Kernel not drained");
}
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try {
        if (app.arguments().contains("--measured")) verifyMeasured();
        else verify();
        return 0;
    }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
