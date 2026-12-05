// Manual check, not part of ctest: sends one real request to Nexus Mods
// through NexusClient and prints the parsed page. Needs network access.

#include "api/json_interface.hpp"
#include "mod_cache.hpp"
#include "nexus_client.hpp"
#include "xscal/json.hpp"

#include <chrono>
#include <cstdio>
#include <thread>

namespace mb = fallout76::modBrowser;

int main()
{
    xscal::json::bind(sf::jsonapi::Interface());
    mb::NexusClient client{"live-test"};
    mb::ModQuery query;
    query.count = 3;
    query.sort = mb::ModSort::Downloads;
    // The first request is replaced before the worker takes it or while it
    // runs; only the second result may arrive.
    const std::uint64_t first = client.request(query);
    query.sort = mb::ModSort::CreatedAt;
    const std::uint64_t second = client.request(query);
    std::printf("sequences %llu then %llu\n", static_cast<unsigned long long>(first),
        static_cast<unsigned long long>(second));

    mb::NexusResult result;
    for (int i = 0; i < 400 && !client.takeResult(result); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    if (result.sequence == 0) {
        std::puts("no result in 20 s");
        return 1;
    }
    std::printf("result sequence %llu, http %d, body %zu bytes, network error '%s'\n",
        static_cast<unsigned long long>(result.sequence), result.httpStatus, result.body.size(),
        result.networkError.c_str());
    const mb::ModPage page = mb::readResponse(result.httpStatus, result.body, result.networkError);
    std::printf("error '%s', totalCount %lld\n", page.error.c_str(),
        static_cast<long long>(page.totalCount));
    for (const mb::ModSummary& mod : page.mods)
        std::printf("  %lld %s (%s)\n", static_cast<long long>(mod.modId), mod.name.c_str(),
            mod.updatedAt.c_str());
    std::puts(mb::writePageJson(result.query, page, -1).c_str());
    client.shutdown();
    return page.error.empty() ? 0 : 1;
}
