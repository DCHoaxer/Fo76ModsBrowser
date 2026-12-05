#include "account_worker.hpp"

#include "ui_text.hpp"

#include <utility>

namespace fallout76::modBrowser {
namespace {

constexpr char kNotLoggedInError[] = "Not logged in to Nexus";

std::string describeRemaining(std::int64_t remaining)
{
    return remaining < 0 ? std::string{"unknown"} : std::to_string(remaining);
}

}

AccountWorker::AccountWorker(std::function<bool()> hasCredential, RestExecutor executor, MillisecondClock clock)
    : hasCredential_(std::move(hasCredential)), executor_(std::move(executor)), clock_(std::move(clock))
{
    if (!hasCredential_()) {
        account_ = accountWithoutKey();
        accountVersion_ = 1;
    }
}

AccountWorker::~AccountWorker()
{
    {
        const std::lock_guard lock{mutex_};
        stopping_ = true;
    }
    wake_.notify_one();
    if (worker_.joinable())
        worker_.join();
}

void AccountWorker::start()
{
    const std::lock_guard lock{mutex_};
    if (!worker_.joinable() && !stopping_)
        worker_ = std::thread{[this] { runWorker(); }};
}

void AccountWorker::pushJob(Job job)
{
    {
        const std::lock_guard lock{mutex_};
        if (stopping_)
            return;
        jobs_.push_back(std::move(job));
    }
    wake_.notify_one();
}

void AccountWorker::queueValidation()
{
    if (!hasCredential_())
        return;
    {
        const std::lock_guard lock{mutex_};
        viewerLoadQueuedAtMs_ = clock_();
        loadQueued_ = true;
    }
    Job job;
    job.kind = Job::Kind::Validate;
    pushJob(std::move(job));
}

void AccountWorker::resetAccount()
{
    {
        const std::lock_guard lock{mutex_};
        keyRejected_ = false;
        viewerLoadQueuedAtMs_.reset();
    }
    setViewerState(ViewerState{});
    if (hasCredential_()) {
        queueValidation();
        return;
    }
    setAccount(accountWithoutKey());
}

void AccountWorker::queueViewerRefreshIfStale()
{
    Job job;
    {
        const std::lock_guard lock{mutex_};
        if (loadQueued_ || accountVersion_ == 0)
            return;
        const std::uint64_t now = clock_();
        if (viewerLoadQueuedAtMs_ && now - *viewerLoadQueuedAtMs_ < kViewerRefreshIntervalMs)
            return;
        if (account_.loggedIn)
            job.kind = Job::Kind::RefreshViewer;
        else if (!keyRejected_ && hasCredential_())
            job.kind = Job::Kind::Validate;
        else
            return;
        viewerLoadQueuedAtMs_ = now;
        loadQueued_ = true;
    }
    pushJob(std::move(job));
}

void AccountWorker::queueEndorsement(std::int64_t modId, bool endorse, std::string version)
{
    Job job;
    job.kind = Job::Kind::Action;
    job.modId = modId;
    job.action = endorse ? ModAction::Endorse : ModAction::Abstain;
    job.version = std::move(version);
    pushJob(std::move(job));
}

void AccountWorker::queueTracking(std::int64_t modId, bool track)
{
    Job job;
    job.kind = Job::Kind::Action;
    job.modId = modId;
    job.action = track ? ModAction::Track : ModAction::Untrack;
    pushJob(std::move(job));
}

void AccountWorker::runWorker()
{
    for (;;) {
        {
            std::unique_lock lock{mutex_};
            wake_.wait(lock, [this] { return stopping_ || !jobs_.empty(); });
            if (stopping_)
                return;
        }
        runNextJob();
    }
}

bool AccountWorker::runNextJob()
{
    Job job;
    {
        const std::lock_guard lock{mutex_};
        if (jobs_.empty())
            return false;
        job = std::move(jobs_.front());
        jobs_.pop_front();
        if (job.kind != Job::Kind::Action)
            loadQueued_ = false;
    }
    switch (job.kind) {
    case Job::Kind::Validate: runValidation(); break;
    case Job::Kind::RefreshViewer: loadViewerState(); break;
    case Job::Kind::Action: runAction(job); break;
    }
    return true;
}

RestResponse AccountWorker::send(const RestRequest& request)
{
    RestResponse response = executor_(request);
    noteRateLimit(response);
    return response;
}

// Logs the first response that carries the headers, and every response after the
// remaining count dropped under kLowRateLimitRemaining.
void AccountWorker::noteRateLimit(const RestResponse& response)
{
    if (response.dailyRemaining < 0 && response.hourlyRemaining < 0)
        return;
    const bool isLow = (response.dailyRemaining >= 0 && response.dailyRemaining < kLowRateLimitRemaining) ||
        (response.hourlyRemaining >= 0 && response.hourlyRemaining < kLowRateLimitRemaining);
    {
        const std::lock_guard lock{mutex_};
        if (loggedRateLimit_ && !isLow)
            return;
        loggedRateLimit_ = true;
    }
    logLine("[account] rate limit remaining: daily " + describeRemaining(response.dailyRemaining) +
        ", hourly " + describeRemaining(response.hourlyRemaining));
}

void AccountWorker::runValidation()
{
    const RestResponse response = send(buildValidateRequest());
    const AccountInfo account = readValidateResponse(response);
    {
        const std::lock_guard lock{mutex_};
        keyRejected_ = response.httpStatus == 401;
    }
    setAccount(account);
    if (!account.loggedIn) {
        logLine("[account] validation failed: " + account.error);
        return;
    }
    logLine("[account] logged in as " + account.name + " (premium " + (account.premium ? "yes" : "no") + ")");
    loadViewerState();
}

// Each of the two lists that loads replaces its part of the state; a list that fails keeps
// the old part. The state is published when at least one list loaded.
void AccountWorker::loadViewerState()
{
    ViewerState state;
    {
        const std::lock_guard lock{mutex_};
        state = viewerState_;
    }
    bool loadedAny = false;

    const RestResponse endorsements = send(buildEndorsementsRequest());
    if (isSuccessStatus(endorsements.httpStatus) && endorsements.networkError.empty()) {
        ModIdList list = parseEndorsements(endorsements.body, kFallout76Domain);
        if (list.error.empty()) {
            state.endorsed = std::move(list.modIds);
            loadedAny = true;
        } else {
            logLine("[viewer] endorsements response unreadable: " + list.error);
        }
    } else {
        logLine("[viewer] endorsements request failed: " + mapRestError(endorsements));
    }

    // The limit is shared by all requests, so the second one would be refused too.
    if (endorsements.httpStatus == 429) {
        logLine("[viewer] tracked mods request skipped: rate limit reached");
        return;
    }

    const RestResponse tracked = send(buildTrackedModsRequest());
    if (isSuccessStatus(tracked.httpStatus) && tracked.networkError.empty()) {
        ModIdList list = parseTrackedMods(tracked.body, kFallout76Domain);
        if (list.error.empty()) {
            state.tracked = std::move(list.modIds);
            loadedAny = true;
        } else {
            logLine("[viewer] tracked mods response unreadable: " + list.error);
        }
    } else {
        logLine("[viewer] tracked mods request failed: " + mapRestError(tracked));
    }

    if (!loadedAny)
        return;
    logLine("[viewer] " + std::string{kFallout76Domain} + ": " + std::to_string(state.endorsed.size()) +
        " endorsed, " + std::to_string(state.tracked.size()) + " tracked");
    setViewerState(state);
}

void AccountWorker::runAction(const Job& job)
{
    ActionResult result{job.modId, job.action, false, {}};
    bool loggedIn = false;
    {
        const std::lock_guard lock{mutex_};
        loggedIn = account_.loggedIn;
    }

    if (!loggedIn) {
        result.error = uiText("msg_not_logged_in", kNotLoggedInError);
    } else {
        const bool isEndorsement = job.action == ModAction::Endorse || job.action == ModAction::Abstain;
        const RestRequest request = isEndorsement
            ? buildEndorsementRequest(job.modId, job.action == ModAction::Endorse, job.version)
            : buildTrackingRequest(job.modId, job.action == ModAction::Track);
        const RestResponse response = send(request);
        result.ok = response.networkError.empty() && isSuccessStatus(response.httpStatus);
        if (!result.ok)
            result.error = mapRestError(response);
    }

    if (result.ok) {
        ViewerState state;
        {
            const std::lock_guard lock{mutex_};
            state = viewerState_;
        }
        switch (job.action) {
        case ModAction::Endorse: state.endorsed.insert(job.modId); break;
        case ModAction::Abstain: state.endorsed.erase(job.modId); break;
        case ModAction::Track: state.tracked.insert(job.modId); break;
        case ModAction::Untrack: state.tracked.erase(job.modId); break;
        }
        setViewerState(state);
    }
    {
        const std::lock_guard lock{mutex_};
        actionResults_.push_back(result);
    }
    if (result.ok)
        logLine("[viewer] " + std::string{actionName(job.action)} + " mod " + std::to_string(job.modId) + ": ok");
    else
        logLine("[viewer] " + std::string{actionName(job.action)} + " mod " + std::to_string(job.modId) +
            " failed: " + result.error);
}

void AccountWorker::setAccount(const AccountInfo& account)
{
    const std::lock_guard lock{mutex_};
    if (accountVersion_ != 0 && account == account_)
        return;
    account_ = account;
    ++accountVersion_;
}

void AccountWorker::setViewerState(const ViewerState& state)
{
    const std::lock_guard lock{mutex_};
    if (viewerVersion_ != 0 && state == viewerState_)
        return;
    viewerState_ = state;
    ++viewerVersion_;
}

void AccountWorker::logLine(std::string line)
{
    const std::lock_guard lock{mutex_};
    logLines_.push_back(std::move(line));
}

std::optional<AccountSnapshot> AccountWorker::takeAccountIfChanged(std::uint64_t& lastSeenVersion)
{
    const std::lock_guard lock{mutex_};
    if (accountVersion_ == 0 || accountVersion_ == lastSeenVersion)
        return std::nullopt;
    lastSeenVersion = accountVersion_;
    return AccountSnapshot{accountVersion_, account_};
}

std::optional<ViewerSnapshot> AccountWorker::takeViewerStateIfChanged(std::uint64_t& lastSeenVersion)
{
    const std::lock_guard lock{mutex_};
    if (viewerVersion_ == 0 || viewerVersion_ == lastSeenVersion)
        return std::nullopt;
    lastSeenVersion = viewerVersion_;
    return ViewerSnapshot{viewerVersion_, viewerState_};
}

std::vector<ActionResult> AccountWorker::takeActionResults()
{
    const std::lock_guard lock{mutex_};
    return std::exchange(actionResults_, {});
}

std::vector<std::string> AccountWorker::takeLogLines()
{
    const std::lock_guard lock{mutex_};
    return std::exchange(logLines_, {});
}

}
