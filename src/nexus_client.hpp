#pragma once

#include "mod_page.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace fallout76::modBrowser {

// The outcome of one POST to the Nexus Mods GraphQL endpoint.
struct NexusResult final {
    std::uint64_t sequence{};
    ModQuery query;
    // 0 when no HTTP response was received.
    int httpStatus{};
    std::string body;
    // Not empty when the request failed before an HTTP status was read.
    std::string networkError;
};

// Sends GraphQL requests on one worker thread, so the caller never waits for
// the network. The thread starts with the first request() and ends in
// shutdown().
//
// Only the newest request counts. A request() replaces a queued request that
// has not started and aborts the request in flight by closing its WinHTTP
// handles; the result of the aborted request is dropped. takeResult()
// therefore returns the result of the last request() only.
//
// A request that fails before any HTTP status was read on a connection that was
// already open is sent once more on a new connection, because the server may
// have closed an idle keep-alive connection.
//
// The requests carry no credential: everything the plugin asks the GraphQL endpoint is public, and
// Nexus Mods does not allow a personal API key in a public application.
class NexusClient final {
public:
    explicit NexusClient(std::string applicationVersion);
    ~NexusClient();
    NexusClient(const NexusClient&) = delete;
    NexusClient& operator=(const NexusClient&) = delete;

    // Queues the query and returns its sequence number. Does not block.
    std::uint64_t request(const ModQuery& query);
    // Queues any GraphQL request body. The result carries the given query,
    // which callers of other request kinds can leave default.
    std::uint64_t send(std::string body, const ModQuery& query = {});
    // Drops the queued request and any stored result, and aborts the request in
    // flight. Used when a page is answered from the cache.
    void cancelRequests();
    // Moves the stored result out. Returns false when none is ready.
    [[nodiscard]] bool takeResult(NexusResult& result);
    // Stops the worker. A request in flight is aborted by closing its WinHTTP
    // handles. Safe to call more than once.
    void shutdown();

private:
    struct Pending final {
        std::uint64_t sequence{};
        ModQuery query;
        std::string body;
    };
    // WinHTTP handles of the worker. They stay open between requests so the
    // TLS connection is reused. shutdown() closes them from another thread to
    // abort a request in flight, so each slot is exchanged to null before it is
    // closed.
    struct Handles final {
        std::atomic<void*> session{};
        std::atomic<void*> connection{};
        std::atomic<void*> request{};
    };

    void runWorker();
    NexusResult sendRequest(const Pending& pending);
    NexusResult sendOnce(const Pending& pending);
    // True when shutdown() was called or a newer request()/cancelRequests() replaced `pending`.
    bool isObsolete(const Pending& pending);
    // Closes the request and the connection of the request in flight, so its blocked
    // WinHTTP call fails. The caller holds mutex_.
    void abortInFlight() noexcept;
    void closeHandles() noexcept;

    const std::string applicationVersion_;

    std::mutex mutex_;
    std::condition_variable wake_;
    std::thread worker_;
    bool stopping_{};
    // The worker took a request from queued_ and has not stored its result yet.
    bool inFlight_{};
    std::uint64_t latestSequence_{};
    std::optional<Pending> queued_;
    std::optional<NexusResult> finished_;
    Handles handles_;
};

}
