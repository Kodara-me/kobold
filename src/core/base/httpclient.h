// SPDX-License-Identifier: MIT

#pragma once

#include "eventloop.h"
#include "url.h"

#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Kobold
{

struct HttpRequest {
    std::string method = "GET";
    Url url;
    // Secrets are in the headers or the address: neither is ever logged.
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;
    // The longest silence of the server before the request is given up.
    std::chrono::milliseconds timeout{30000};
    // Follow redirections to the same server only (the headers hold a key), or anywhere but from
    // https to http.
    bool sameOriginOnly = true;
    // Writes the body of a 2xx answer to this file, which must not exist, instead of keeping it.
    std::string outputPath;
    // The largest body kept in memory.
    std::size_t maxBodySize = std::size_t(256) << 20;
};

struct HttpResponse {
    // 0 when the server did not answer.
    int status = 0;
    std::string body;
    bool timedOut = false;
    // Why there is no complete answer, in the user's language where the system gives it.
    std::string error;
    // The output file could not be written; error says why.
    bool fileFailed = false;

    bool succeeded() const
    {
        return error.empty() && !timedOut && status >= 200 && status < 300;
    }
};

// Sends requests over HTTP(S). Transfers run on a thread of their own, at most six at a time to a
// server; answers come on the event loop. Neither cookies, proxies nor ~/.netrc are used.
class HttpClient
{
public:
    using Callback = std::function<void(HttpResponse)>;

    HttpClient();
    // Gives the running requests up, without calling their callbacks.
    ~HttpClient();
    HttpClient(const HttpClient &) = delete;
    HttpClient &operator=(const HttpClient &) = delete;

    // Safe from the event loop only. callback is called once, on the loop.
    void send(HttpRequest request, Callback callback);

private:
    class Worker;
    std::shared_ptr<Worker> m_worker;
    Lifetime m_lifetime;
};

} // namespace Kobold
