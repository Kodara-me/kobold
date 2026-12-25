// SPDX-License-Identifier: MIT

#pragma once

#include "base/eventloop.h"
#include "base/text.h"
#include "base/url.h"

#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/read_until.hpp>
#include <boost/asio/write.hpp>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace Kobold::Testing
{

// Minimal HTTP/1.1 server for client tests, on the test's event loop: canned responses keyed by
// "METHOD /path", one request per connection, every received request recorded.
class FakeHttpServer
{
    using Tcp = boost::asio::ip::tcp;

public:
    struct Request {
        std::string method;
        // Path including the query string.
        std::string target;
        // Header names in lower case.
        std::map<std::string, std::string> headers;
        std::string body;

        std::string header(const std::string &name) const
        {
            const auto found = headers.find(name);
            return found == headers.end() ? std::string() : found->second;
        }
        // A value of the address, decoded; empty when it is not there.
        std::string query(const std::string &name) const
        {
            const std::size_t mark = target.find('?');
            for (const std::string &pair : Text::split(mark == std::string::npos ? std::string() : target.substr(mark + 1), '&')) {
                if (pair.starts_with(name + '=')) {
                    return Text::percentDecoded(pair.substr(name.size() + 1));
                }
            }
            return {};
        }
    };

    struct Response {
        int status = 200;
        std::string body = {};
        std::string contentType = "application/json";
        // Whole lines, such as "Location: /elsewhere".
        StringList headers = {};
        // Never answers.
        bool silent = false;
    };

    FakeHttpServer()
        : m_acceptor(EventLoop::current().context(), Tcp::endpoint(boost::asio::ip::address_v4::loopback(), 0))
        , m_port(m_acceptor.local_endpoint().port())
    {
        accept();
    }

    Url url() const
    {
        return Url::parse("http://127.0.0.1:" + std::to_string(m_port));
    }

    // Path without query string, e.g. "GET /api/v1/books/A".
    void setResponse(const std::string &methodAndPath, Response response)
    {
        m_responses[methodAndPath] = std::move(response);
    }

    // Computes the response from the request; takes precedence over setResponse().
    void setHandler(const std::string &methodAndPath, std::function<Response(const Request &)> handler)
    {
        m_handlers[methodAndPath] = std::move(handler);
    }

    const std::vector<Request> &requests() const
    {
        return m_requests;
    }

private:
    struct Connection {
        explicit Connection(Tcp::socket connected)
            : socket(std::move(connected))
        {
        }
        Tcp::socket socket;
        std::string buffer;
        std::string reply;
    };

    void accept()
    {
        m_acceptor.async_accept(m_lifetime.guard([this](const boost::system::error_code &error, Tcp::socket socket) {
            if (!error) {
                const auto connection = std::make_shared<Connection>(std::move(socket));
                m_connections.push_back(connection);
                read(connection);
                accept();
            }
        }));
    }

    void read(const std::shared_ptr<Connection> &connection)
    {
        const auto chunk = std::make_shared<std::string>(65536, '\0');
        connection->socket.async_read_some(boost::asio::buffer(*chunk),
                                           m_lifetime.guard([this, connection, chunk](const boost::system::error_code &error, std::size_t size) {
                                               connection->buffer.append(*chunk, 0, size);
                                               if (!error && !answer(connection)) {
                                                   read(connection);
                                               }
                                           }));
    }

    // False while the request is not complete.
    bool answer(const std::shared_ptr<Connection> &connection)
    {
        const std::size_t headerEnd = connection->buffer.find("\r\n\r\n");
        if (headerEnd == std::string::npos) {
            return false;
        }
        Request request;
        const StringList lines = Text::split(std::string_view(connection->buffer).substr(0, headerEnd), '\n');
        const StringList requestLine = Text::split(Text::trimmed(lines.front()), ' ');
        request.method = requestLine.at(0);
        request.target = requestLine.at(1);
        for (std::size_t i = 1; i < lines.size(); ++i) {
            const std::size_t colon = lines[i].find(':');
            request.headers[Text::toLower(lines[i].substr(0, colon))] = Text::trimmed(std::string_view(lines[i]).substr(colon + 1));
        }
        const auto length = std::size_t(Text::toInteger(request.header("content-length")).value_or(0));
        if (connection->buffer.size() - headerEnd - 4 < length) {
            return false;
        }
        request.body = connection->buffer.substr(headerEnd + 4, length);
        m_requests.push_back(request);

        const std::string key = request.method + ' ' + request.target.substr(0, request.target.find('?'));
        Response response{404, R"({"error":"Not Found"})"};
        if (const auto handler = m_handlers.find(key); handler != m_handlers.end()) {
            response = handler->second(request);
        } else if (const auto canned = m_responses.find(key); canned != m_responses.end()) {
            response = canned->second;
        }
        if (response.silent) {
            return true;
        }

        std::string &reply = connection->reply;
        reply = "HTTP/1.1 " + std::to_string(response.status) + " Status\r\n";
        for (const std::string &header : response.headers) {
            reply += header + "\r\n";
        }
        if (response.status != 204) {
            reply += "Content-Type: " + response.contentType + "\r\nContent-Length: " + std::to_string(response.body.size()) + "\r\n";
        }
        reply += "Connection: close\r\n\r\n";
        if (response.status != 204) {
            reply += response.body;
        }
        boost::asio::async_write(connection->socket, boost::asio::buffer(reply), [connection](const boost::system::error_code &, std::size_t) {
            boost::system::error_code ignored;
            connection->socket.shutdown(Tcp::socket::shutdown_both, ignored);
        });
        return true;
    }

    Tcp::acceptor m_acceptor;
    unsigned short m_port;
    std::map<std::string, Response> m_responses;
    std::map<std::string, std::function<Response(const Request &)>> m_handlers;
    std::vector<Request> m_requests;
    std::vector<std::shared_ptr<Connection>> m_connections;
    Lifetime m_lifetime;
};

} // namespace Kobold::Testing
