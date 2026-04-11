#pragma once
#include<asio.hpp>
#include "Route.h"
#include "Middleware.h"
#include <asio/ssl.hpp>
#include <memory>
#include <string>
#include <functional>
#include "ProtocolHandler.h"

#define SESSION_CLASS_DEFINED
#include "LogMacros.h"

namespace crow
{
    using ssl_socket = asio::ssl::stream<asio::ip::tcp::socket>;

    class Session : public std::enable_shared_from_this<Session> {
    public:
        Session(asio::io_context& io, asio::ssl::context& ssl_ctx, Route& route, 
                std::vector<std::shared_ptr<IMiddleware>> middlewares);

        ssl_socket& get_socket();
        void update_client_ip(const std::string& ip);

        Session(const Session&) = delete;
        Session& operator=(const Session&) = delete;
        Session(Session&&) = default;
        Session& operator=(Session&&) = default;

        uint64_t get_session_id() const;
        const std::string& get_client_ip() const;
        const std::string& get_trace_id() const;

        void log_trace(const std::string& msg, uint32_t stream_id = 0);
        void log_debug(const std::string& msg, uint32_t stream_id = 0);
        void log_error(const std::string& msg, uint32_t stream_id = 0);

        void start();
        void send_ws_string(const std::string& message);
        void setClean(std::function<void()> fun);
        ~Session();

    private:
        ssl_socket socket_;
        Route& router_;
        std::vector<std::shared_ptr<IMiddleware>> middlewares_;
        
        std::function<void()> clean_;
        std::unique_ptr<ProtocolHandler> protocol_handler_;
        
        uint64_t session_id_;
        std::string client_ip_;
        std::string trace_id_;
        
        void detect_protocol_and_start();
    };

    inline uint64_t get_session_id_from_ptr(const std::shared_ptr<Session>& session) {
        return session ? session->get_session_id() : 0;
    }
}
