// SPDX-License-Identifier: MIT

#include "eventloop.h"

#include <boost/asio/post.hpp>

#include <cassert>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace Kobold
{

namespace
{
thread_local EventLoop *s_current = nullptr;

// Background threads still running, waited for before the loop they post to disappears.
std::mutex s_threadsMutex;
std::condition_variable s_threadsDone;
int s_threads = 0;
}

EventLoop::EventLoop()
    : m_work(boost::asio::make_work_guard(m_context))
{
    if (!s_current) {
        s_current = this;
    }
}

EventLoop::~EventLoop()
{
    std::unique_lock lock(s_threadsMutex);
    s_threadsDone.wait(lock, []() {
        return s_threads == 0;
    });
    if (s_current == this) {
        s_current = nullptr;
    }
}

EventLoop &EventLoop::current()
{
    assert(s_current);
    return *s_current;
}

void EventLoop::post(std::function<void()> function)
{
    boost::asio::post(m_context, std::move(function));
}

int EventLoop::run()
{
    m_quit = false;
    m_context.restart();
    while (!m_quit) {
        m_context.run_one();
    }
    return m_code;
}

void EventLoop::quit(int code)
{
    post([this, code]() {
        m_code = code;
        m_quit = true;
    });
}

void EventLoop::runFor(std::chrono::milliseconds duration)
{
    m_context.restart();
    m_context.run_one_for(duration);
    m_context.poll();
}

void startBackgroundThread(std::function<void()> function)
{
    {
        const std::lock_guard lock(s_threadsMutex);
        ++s_threads;
    }
    std::thread([function = std::move(function)]() mutable {
        function();
        function = nullptr;
        const std::lock_guard lock(s_threadsMutex);
        --s_threads;
        s_threadsDone.notify_all();
    }).detach();
}

Timer::Timer()
    : m_timer(EventLoop::current().context())
    , m_generation(std::make_shared<int>(0))
{
}

Timer::~Timer()
{
    stop();
}

void Timer::start(std::chrono::milliseconds delay, std::function<void()> function)
{
    stop();
    m_active = true;
    schedule(delay, std::chrono::milliseconds::zero(), std::make_shared<std::function<void()>>(std::move(function)));
}

void Timer::startRepeating(std::chrono::milliseconds interval, std::function<void()> function)
{
    stop();
    m_active = true;
    schedule(interval, interval, std::make_shared<std::function<void()>>(std::move(function)));
}

void Timer::stop()
{
    // A wait that already ended is still queued: the generation tells it that it is out of date.
    ++*m_generation;
    m_active = false;
    m_timer.cancel();
}

bool Timer::isActive() const
{
    return m_active;
}

void Timer::schedule(std::chrono::milliseconds delay, std::chrono::milliseconds interval, std::shared_ptr<std::function<void()>> function)
{
    m_timer.expires_after(delay);
    m_timer.async_wait([this, interval, function, generation = m_generation, started = *m_generation](const boost::system::error_code &) {
        if (*generation != started) {
            return;
        }
        if (interval > std::chrono::milliseconds::zero()) {
            schedule(interval, interval, function);
        } else {
            m_active = false;
        }
        (*function)();
    });
}

} // namespace Kobold
