// SPDX-License-Identifier: MIT

#include "httpclient.h"
#include "text.h"

#include <curl/curl.h>

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <thread>

namespace Kobold
{

namespace
{
using Clock = std::chrono::steady_clock;
constexpr int MaxRedirections = 10;

std::string systemError(int code)
{
    return Text::validUtf8(std::strerror(code));
}

struct Transfer {
    HttpRequest request;
    HttpClient::Callback callback;
    HttpResponse response;
    Clock::time_point lastActivity;
    curl_off_t moved = 0;
    int redirections = 0;
    int file = -1;
    curl_slist *headers = nullptr;
    CURL *handle = nullptr;

    ~Transfer()
    {
        curl_slist_free_all(headers);
        curl_easy_cleanup(handle);
        if (file >= 0) {
            ::close(file);
        }
    }
};

std::size_t receive(char *data, std::size_t, std::size_t size, void *context)
{
    auto *transfer = static_cast<Transfer *>(context);
    long status = 0;
    curl_easy_getinfo(transfer->handle, CURLINFO_RESPONSE_CODE, &status);
    if (transfer->file < 0 || status < 200 || status >= 300) {
        if (transfer->response.body.size() + size > transfer->request.maxBodySize) {
            transfer->response.error = "the answer is too large";
            return 0;
        }
        transfer->response.body.append(data, size);
        return size;
    }
    for (std::size_t done = 0; done < size;) {
        const ssize_t written = ::write(transfer->file, data + done, size - done);
        if (written < 0 && errno == EINTR) {
            continue;
        }
        if (written < 0) {
            transfer->response.fileFailed = true;
            transfer->response.error = systemError(errno);
            return 0;
        }
        done += std::size_t(written);
    }
    return size;
}

int progressed(void *context, curl_off_t, curl_off_t downloaded, curl_off_t, curl_off_t uploaded)
{
    // libcurl calls this about once per second even when nothing moves.
    auto *transfer = static_cast<Transfer *>(context);
    if (transfer->moved != downloaded + uploaded) {
        transfer->moved = downloaded + uploaded;
        transfer->lastActivity = Clock::now();
    }
    return 0;
}
}

class HttpClient::Worker
{
public:
    explicit Worker(EventLoop &loop)
        : m_loop(loop)
    {
        static const CURLcode initialized = curl_global_init(CURL_GLOBAL_DEFAULT);
        static_cast<void>(initialized);
        m_multi = curl_multi_init();
        curl_multi_setopt(m_multi, CURLMOPT_MAX_HOST_CONNECTIONS, 6L);
        m_thread = std::thread([this]() {
            run();
        });
    }

    ~Worker()
    {
        {
            const std::lock_guard lock(m_mutex);
            m_stopping = true;
        }
        curl_multi_wakeup(m_multi);
        m_thread.join();
        for (const auto &[handle, transfer] : m_running) {
            curl_multi_remove_handle(m_multi, handle);
        }
        m_running.clear();
        curl_multi_cleanup(m_multi);
    }

    void add(std::unique_ptr<Transfer> transfer)
    {
        {
            const std::lock_guard lock(m_mutex);
            m_added.push_back(std::move(transfer));
        }
        curl_multi_wakeup(m_multi);
    }

private:
    void run()
    {
        for (;;) {
            std::deque<std::unique_ptr<Transfer>> added;
            {
                const std::lock_guard lock(m_mutex);
                if (m_stopping) {
                    return;
                }
                added.swap(m_added);
            }
            for (auto &transfer : added) {
                start(std::move(transfer));
            }
            int running = 0;
            curl_multi_perform(m_multi, &running);
            finishEnded();
            abandonSilent();
            // Timeouts are checked at least this often.
            curl_multi_poll(m_multi, nullptr, 0, m_running.empty() ? 60000 : 50, nullptr);
        }
    }

    void start(std::unique_ptr<Transfer> transfer)
    {
        if (!transfer->request.outputPath.empty()) {
            transfer->file = ::open(transfer->request.outputPath.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
            if (transfer->file < 0) {
                transfer->response.fileFailed = true;
                transfer->response.error = systemError(errno);
                answer(std::move(transfer));
                return;
            }
        }
        for (const auto &[name, value] : transfer->request.headers) {
            transfer->headers = curl_slist_append(transfer->headers, (name + ": " + value).c_str());
        }
        // Without these, libcurl announces a large body and waits, or adds a form's content type.
        transfer->headers = curl_slist_append(transfer->headers, "Expect:");
        begin(std::move(transfer));
    }

    void begin(std::unique_ptr<Transfer> transfer)
    {
        CURL *handle = curl_easy_init();
        curl_easy_cleanup(transfer->handle);
        transfer->handle = handle;
        const HttpRequest &request = transfer->request;
        curl_easy_setopt(handle, CURLOPT_URL, request.url.toString().c_str());
        curl_easy_setopt(handle, CURLOPT_PROTOCOLS_STR, "http,https");
        curl_easy_setopt(handle, CURLOPT_PROXY, "");
        curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(handle, CURLOPT_PATH_AS_IS, 1L);
        curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 0L);
        curl_easy_setopt(handle, CURLOPT_HTTPHEADER, transfer->headers);
        curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, receive);
        curl_easy_setopt(handle, CURLOPT_WRITEDATA, transfer.get());
        curl_easy_setopt(handle, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(handle, CURLOPT_XFERINFOFUNCTION, progressed);
        curl_easy_setopt(handle, CURLOPT_XFERINFODATA, transfer.get());
        // The silence is measured here, connection included.
        curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT_MS, long(request.timeout.count()));
        if (request.method != "GET") {
            curl_easy_setopt(handle, CURLOPT_CUSTOMREQUEST, request.method.c_str());
        }
        if (!request.body.empty() || request.method == "POST") {
            curl_easy_setopt(handle, CURLOPT_POSTFIELDSIZE_LARGE, curl_off_t(request.body.size()));
            curl_easy_setopt(handle, CURLOPT_POSTFIELDS, request.body.c_str());
        }
        transfer->lastActivity = Clock::now();
        transfer->moved = 0;
        curl_multi_add_handle(m_multi, handle);
        m_running[handle] = std::move(transfer);
    }

    void finishEnded()
    {
        int left = 0;
        while (const CURLMsg *message = curl_multi_info_read(m_multi, &left)) {
            if (message->msg != CURLMSG_DONE) {
                continue;
            }
            const CURLcode code = message->data.result;
            finish(take(message->easy_handle), code);
        }
    }

    std::unique_ptr<Transfer> take(CURL *handle)
    {
        const auto found = m_running.find(handle);
        std::unique_ptr<Transfer> transfer = std::move(found->second);
        m_running.erase(found);
        curl_multi_remove_handle(m_multi, handle);
        return transfer;
    }

    void finish(std::unique_ptr<Transfer> transfer, CURLcode code)
    {
        long status = 0;
        curl_easy_getinfo(transfer->handle, CURLINFO_RESPONSE_CODE, &status);
        HttpResponse &response = transfer->response;
        response.status = int(status);
        if (code == CURLE_OPERATION_TIMEDOUT) {
            response.timedOut = true;
        } else if (code != CURLE_OK && response.error.empty()) {
            long systemCode = 0;
            curl_easy_getinfo(transfer->handle, CURLINFO_OS_ERRNO, &systemCode);
            response.error = code == CURLE_COULDNT_CONNECT && systemCode != 0 ? systemError(int(systemCode)) : curl_easy_strerror(code);
        }
        if (code == CURLE_OK && redirect(transfer)) {
            return;
        }
        answer(std::move(transfer));
    }

    // Sends the request again to where the server says, when that is allowed.
    bool redirect(std::unique_ptr<Transfer> &transfer)
    {
        const int status = transfer->response.status;
        const char *address = nullptr;
        curl_easy_getinfo(transfer->handle, CURLINFO_REDIRECT_URL, &address);
        if (status < 300 || status >= 400 || !address || transfer->redirections >= MaxRedirections) {
            return false;
        }
        HttpRequest &request = transfer->request;
        const Url target = Url::parse(address);
        const bool allowed = request.sameOriginOnly ? target.hasSameOrigin(request.url) : target.scheme == "https" || target.scheme == request.url.scheme;
        if (!target.isValid() || !allowed) {
            return false;
        }
        if (status == 303 || ((status == 301 || status == 302) && request.method == "POST")) {
            request.method = "GET";
            request.body.clear();
        }
        request.url = target;
        transfer->response = HttpResponse{};
        ++transfer->redirections;
        begin(std::move(transfer));
        return true;
    }

    void abandonSilent()
    {
        const Clock::time_point now = Clock::now();
        std::vector<CURL *> silent;
        for (const auto &[handle, transfer] : m_running) {
            if (now - transfer->lastActivity > transfer->request.timeout) {
                silent.push_back(handle);
            }
        }
        for (CURL *handle : silent) {
            std::unique_ptr<Transfer> transfer = take(handle);
            transfer->response.timedOut = true;
            answer(std::move(transfer));
        }
    }

    void answer(std::unique_ptr<Transfer> transfer)
    {
        if (transfer->file >= 0) {
            const int file = transfer->file;
            transfer->file = -1;
            if (::close(file) != 0 && transfer->response.succeeded()) {
                transfer->response.fileFailed = true;
                transfer->response.error = systemError(errno);
            }
            if (!transfer->response.succeeded()) {
                ::unlink(transfer->request.outputPath.c_str());
            }
        }
        m_loop.post([callback = std::move(transfer->callback), response = std::move(transfer->response)]() mutable {
            callback(std::move(response));
        });
    }

    EventLoop &m_loop;
    CURLM *m_multi = nullptr;
    std::mutex m_mutex;
    std::deque<std::unique_ptr<Transfer>> m_added;
    bool m_stopping = false;
    // Used by the thread only.
    std::map<CURL *, std::unique_ptr<Transfer>> m_running;
    std::thread m_thread;
};

HttpClient::HttpClient()
    : m_worker(std::make_shared<Worker>(EventLoop::current()))
{
}

HttpClient::~HttpClient() = default;

void HttpClient::send(HttpRequest request, Callback callback)
{
    auto transfer = std::make_unique<Transfer>();
    transfer->request = std::move(request);
    transfer->callback = m_lifetime.guard(std::move(callback));
    m_worker->add(std::move(transfer));
}

} // namespace Kobold
