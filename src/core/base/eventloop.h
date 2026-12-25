// SPDX-License-Identifier: MIT

#pragma once

#include <boost/asio/executor_work_guard.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/steady_timer.hpp>

#include <chrono>
#include <functional>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

namespace Kobold
{

// The thread that runs Kobold's code: the main thread of the command line, a thread of its own in
// the application. Every callback runs there. The first loop a thread creates is its current one.
class EventLoop
{
public:
    EventLoop();
    ~EventLoop();
    EventLoop(const EventLoop &) = delete;
    EventLoop &operator=(const EventLoop &) = delete;

    static EventLoop &current();

    boost::asio::io_context &context()
    {
        return m_context;
    }
    // Calls function on the loop's next turn. Safe from any thread.
    void post(std::function<void()> function);
    // Runs until quit(), and returns its code.
    int run();
    void quit(int code = 0);
    // Runs what is ready, waiting at most duration for something to do; for tests.
    void runFor(std::chrono::milliseconds duration);

private:
    boost::asio::io_context m_context;
    boost::asio::executor_work_guard<boost::asio::io_context::executor_type> m_work;
    int m_code = 0;
    bool m_quit = false;
};

// Tells callbacks whether the object they use still exists. Declare it last in a class, so that it
// ends first.
class Lifetime
{
public:
    Lifetime()
        : m_alive(std::make_shared<char>())
    {
    }
    ~Lifetime()
    {
        m_alive.reset();
        for (const auto &function : m_atEnd) {
            function();
        }
    }
    Lifetime(const Lifetime &) = delete;
    Lifetime &operator=(const Lifetime &) = delete;

    // function, doing nothing once this object is destroyed.
    template<typename Function>
    auto guard(Function function) const
    {
        return [alive = std::weak_ptr<char>(m_alive), function = std::move(function)](auto &&...arguments) mutable {
            if (!alive.expired()) {
                function(std::forward<decltype(arguments)>(arguments)...);
            }
        };
    }
    // Calls function on the loop's next turn, unless this object is destroyed before.
    void later(std::function<void()> function) const
    {
        EventLoop::current().post(guard(std::move(function)));
    }

    // Calls function when this object is destroyed.
    void atEnd(std::function<void()> function) const
    {
        m_atEnd.push_back(std::move(function));
    }

private:
    std::shared_ptr<char> m_alive;
    mutable std::vector<std::function<void()>> m_atEnd;
};

// Starts a thread the loop waits for before it is destroyed.
void startBackgroundThread(std::function<void()> function);

// Runs work on another thread, then then(result) on the loop, unless owner is destroyed before.
// work must only use what it holds.
template<typename Work, typename Then>
void runInBackground(const Lifetime &owner, Work work, Then then)
{
    using Result = std::invoke_result_t<Work>;
    EventLoop &loop = EventLoop::current();
    auto finish = std::make_shared<std::function<void(Result)>>(owner.guard(std::move(then)));
    auto guard = std::make_shared<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>>(loop.context().get_executor());
    startBackgroundThread([&loop, finish, guard, work = std::move(work)]() mutable {
        auto result = std::make_shared<Result>(work());
        loop.post([finish, result]() {
            (*finish)(std::move(*result));
        });
        guard.reset();
    });
}

// A timer on the loop, stopped when it is destroyed.
class Timer
{
public:
    Timer();
    ~Timer();

    void start(std::chrono::milliseconds delay, std::function<void()> function);
    void startRepeating(std::chrono::milliseconds interval, std::function<void()> function);
    void stop();
    bool isActive() const;

private:
    void schedule(std::chrono::milliseconds delay, std::chrono::milliseconds interval, std::shared_ptr<std::function<void()>> function);

    boost::asio::steady_timer m_timer;
    std::shared_ptr<int> m_generation;
    bool m_active = false;
};

// Functions called in the order they were added.
template<typename... Arguments>
class Signal
{
public:
    void connect(std::function<void(Arguments...)> function)
    {
        m_functions->push_back(std::move(function));
    }
    void operator()(Arguments... arguments) const
    {
        // A function may destroy the object holding this signal, or add another function.
        const auto functions = m_functions;
        for (std::size_t i = 0; i < functions->size(); ++i) {
            const auto function = (*functions)[i];
            function(arguments...);
        }
    }

private:
    std::shared_ptr<std::vector<std::function<void(Arguments...)>>> m_functions = std::make_shared<std::vector<std::function<void(Arguments...)>>>();
};

} // namespace Kobold
