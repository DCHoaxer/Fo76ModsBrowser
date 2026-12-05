#pragma once

#include "account_client.hpp"
#include "viewer_state.hpp"

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace fallout76::modBrowser {

// Milliseconds on a clock that never goes backwards.
using MillisecondClock = std::function<std::uint64_t()>;

// How long a loaded viewer state is kept before the window opening loads it again.
inline constexpr std::uint64_t kViewerRefreshIntervalMs = 5 * 60 * 1000;
// The remaining request count under which every response is logged.
inline constexpr std::int64_t kLowRateLimitRemaining = 100;

// One finished endorse, abstain, track or untrack request.
struct ActionResult final {
    std::int64_t modId{};
    ModAction action{ModAction::Endorse};
    bool ok{};
    std::string error;
};

// The account and the viewer state with the number of the change that produced them. A
// number of 0 means the value is not known yet.
struct AccountSnapshot final {
    std::uint64_t version{};
    AccountInfo account;
};
struct ViewerSnapshot final {
    std::uint64_t version{};
    ViewerState state;
};

// Runs the Nexus Mods v1 requests of the logged-in user on one worker thread, so the movie
// thread never waits for the network. The jobs run in the order they were queued.
//
// The movie thread reads the results with takeAccountIfChanged(), takeViewerStateIfChanged(),
// takeActionResults() and takeLogLines(). The worker does not call the host log itself.
class AccountWorker final {
public:
    // hasCredential tells whether the executor sends a login or an API key (NexusCredentials).
    // Without one the account is known at once as logged out, and queueValidation() does
    // nothing. Actions are still answered, with an error.
    AccountWorker(std::function<bool()> hasCredential, RestExecutor executor, MillisecondClock clock);
    ~AccountWorker();
    AccountWorker(const AccountWorker&) = delete;
    AccountWorker& operator=(const AccountWorker&) = delete;

    // Starts the worker thread. Tests leave it out and call runNextJob().
    void start();
    // Queues the validation of the key. On success the endorsements and tracked mods are
    // loaded right after it. Does nothing without a key.
    void queueValidation();
    // Called after the credential changed (login, logout, rejected refresh). Forgets the account,
    // the viewer state and an earlier key rejection. With a credential the validation is queued;
    // without one the account becomes logged out and the viewer state empty.
    void resetAccount();
    // Called when the window opens. Does nothing when the last load was queued less than
    // kViewerRefreshIntervalMs ago or a load is already queued. Otherwise queues a reload of
    // the viewer state, or, when the earlier validation failed for a reason other than a
    // rejected key, queues the validation again.
    void queueViewerRefreshIfStale();
    // Queues POST .../endorse.json or .../abstain.json.
    void queueEndorsement(std::int64_t modId, bool endorse, std::string version);
    // Queues POST or DELETE /v1/user/tracked_mods.json.
    void queueTracking(std::int64_t modId, bool track);

    // Runs the oldest queued job on the calling thread. Returns false when none is queued.
    bool runNextJob();

    // Return the value when its version differs from lastSeenVersion, and set
    // lastSeenVersion to it.
    [[nodiscard]] std::optional<AccountSnapshot> takeAccountIfChanged(std::uint64_t& lastSeenVersion);
    [[nodiscard]] std::optional<ViewerSnapshot> takeViewerStateIfChanged(std::uint64_t& lastSeenVersion);
    // Moves out the action results that were not taken yet, oldest first.
    [[nodiscard]] std::vector<ActionResult> takeActionResults();
    [[nodiscard]] std::vector<std::string> takeLogLines();

private:
    struct Job final {
        enum class Kind { Validate, RefreshViewer, Action } kind{Kind::Validate};
        std::int64_t modId{};
        ModAction action{ModAction::Endorse};
        std::string version;
    };

    void pushJob(Job job);
    void runWorker();
    void runValidation();
    void loadViewerState();
    void runAction(const Job& job);
    RestResponse send(const RestRequest& request);
    void noteRateLimit(const RestResponse& response);
    void logLine(std::string line);
    void setAccount(const AccountInfo& account);
    void setViewerState(const ViewerState& state);

    const std::function<bool()> hasCredential_;
    const RestExecutor executor_;
    const MillisecondClock clock_;

    std::mutex mutex_;
    std::condition_variable wake_;
    std::thread worker_;
    bool stopping_{};
    std::deque<Job> jobs_;
    std::uint64_t accountVersion_{};
    AccountInfo account_;
    std::uint64_t viewerVersion_{};
    ViewerState viewerState_;
    // When the newest viewer load was queued; empty before the first one.
    std::optional<std::uint64_t> viewerLoadQueuedAtMs_;
    // A validation or viewer reload is queued and has not started.
    bool loadQueued_{};
    bool keyRejected_{};
    bool loggedRateLimit_{};
    std::vector<ActionResult> actionResults_;
    std::vector<std::string> logLines_;
};

}
