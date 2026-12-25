// SPDX-License-Identifier: MIT

#include "processrunner.h"
#include "files.h"

#include <boost/asio/read.hpp>
#include <boost/asio/readable_pipe.hpp>
#include <boost/process/v2/error.hpp>
#include <boost/process/v2/process.hpp>
#include <boost/process/v2/stdio.hpp>

#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <memory>

namespace asio = boost::asio;
namespace process = boost::process::v2;

namespace Kobold::ProcessRunner
{

namespace
{
// Makes the program the leader of a new process group.
struct OwnGroup {
    template<typename Launcher, typename Argv>
    boost::system::error_code on_exec_setup(Launcher &, const boost::filesystem::path &, Argv) const
    {
        return ::setpgid(0, 0) == 0 ? boost::system::error_code() : boost::system::error_code(errno, boost::system::system_category());
    }
};

class Run : public std::enable_shared_from_this<Run>
{
public:
    Run(asio::io_context &context, std::function<void(const Result &)> done)
        : m_context(context)
        , m_output(context)
        , m_errorOutput(context)
        , m_timer(context)
        , m_done(std::move(done))
    {
    }

    ~Run()
    {
        killGroup();
    }

    void start(const std::string &program, const StringList &arguments, std::chrono::milliseconds timeout)
    {
        boost::system::error_code error;
        const std::string path = program.find('/') == std::string::npos ? Files::findProgram(program) : program;
        if (path.empty()) {
            fail(boost::system::errc::make_error_code(boost::system::errc::no_such_file_or_directory).message());
            return;
        }
        m_process.emplace(
            process::default_process_launcher()(m_context, error, path, arguments, process::process_stdio{nullptr, m_output, m_errorOutput}, OwnGroup{}));
        if (error) {
            m_process.reset();
            fail(error.message());
            return;
        }
        m_result.started = true;
        m_group = m_process->id();
        m_pending = 3;
        read(m_output, m_result.output);
        read(m_errorOutput, m_result.errorOutput);
        m_process->async_wait([self = shared_from_this()](const boost::system::error_code &, int) {
            const int status = self->m_process->native_exit_code();
            self->m_result.exited = WIFEXITED(status);
            self->m_result.exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
            self->m_leaderEnded = true;
            self->completed();
            // A process it left behind may hold the pipes open for ever.
            if (self->m_pending > 0) {
                self->m_timer.expires_after(std::chrono::seconds(2));
                self->m_timer.async_wait([self](const boost::system::error_code &cancelled) {
                    if (!cancelled) {
                        self->killGroup();
                        boost::system::error_code ignored;
                        self->m_output.close(ignored);
                        self->m_errorOutput.close(ignored);
                    }
                });
            }
        });
        m_timer.expires_after(timeout);
        m_timer.async_wait([self = shared_from_this()](const boost::system::error_code &cancelled) {
            if (!cancelled && !self->m_leaderEnded) {
                self->m_result.timedOut = true;
                self->killGroup();
            }
        });
    }

    void abandon()
    {
        m_done = nullptr;
        killGroup();
    }

private:
    void read(asio::readable_pipe &pipe, std::string &into)
    {
        asio::async_read(pipe, asio::dynamic_buffer(into), [self = shared_from_this()](const boost::system::error_code &, std::size_t) {
            self->completed();
        });
    }

    void completed()
    {
        if (--m_pending == 0) {
            finish();
        }
    }

    void fail(const std::string &error)
    {
        m_result.error = error;
        asio::post(m_context, [self = shared_from_this()]() {
            self->finish();
        });
    }

    void finish()
    {
        m_timer.cancel();
        m_group = 0;
        if (const auto done = std::exchange(m_done, nullptr)) {
            done(m_result);
        }
    }

    void killGroup()
    {
        if (m_group > 0) {
            ::kill(-m_group, SIGKILL);
        }
    }

    asio::io_context &m_context;
    asio::readable_pipe m_output;
    asio::readable_pipe m_errorOutput;
    asio::steady_timer m_timer;
    std::optional<process::process> m_process;
    std::function<void(const Result &)> m_done;
    Result m_result;
    pid_t m_group = 0;
    int m_pending = 0;
    bool m_leaderEnded = false;
};
}

void run(const Lifetime &owner,
         const std::string &program,
         const StringList &arguments,
         std::chrono::milliseconds timeout,
         std::function<void(const Result &)> done)
{
    const auto run = std::make_shared<Run>(EventLoop::current().context(), owner.guard(std::move(done)));
    owner.atEnd([weak = std::weak_ptr<Run>(run)]() {
        if (const auto running = weak.lock()) {
            running->abandon();
        }
    });
    run->start(program, arguments, timeout);
}

Result runAndWait(const std::string &program, const StringList &arguments, std::chrono::milliseconds timeout)
{
    asio::io_context context;
    Result result;
    std::make_shared<Run>(context, [&result](const Result &ended) {
        result = ended;
    })->start(program, arguments, timeout);
    context.run();
    return result;
}

std::string tail(const std::string &output, std::size_t maxBytes)
{
    const std::string text = Text::trimmed(output);
    if (text.size() <= maxBytes) {
        return text;
    }
    std::size_t start = text.size() - maxBytes;
    // Not in the middle of a character.
    while (start < text.size() && (static_cast<unsigned char>(text[start]) & 0xC0) == 0x80) {
        ++start;
    }
    return "…" + text.substr(start);
}

} // namespace Kobold::ProcessRunner
