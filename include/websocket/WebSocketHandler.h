#pragma once
#include "../ProtocolHandler.h"
#include "../util.h"
#include <asio/ssl.hpp>
#include <deque>
#include <mutex>

namespace crow {

class Session;

namespace websocket {

class WebSocketHandler : public ProtocolHandler {
public:
    WebSocketHandler(std::shared_ptr<Session> session, Route& router, 
                     std::vector<std::shared_ptr<IMiddleware>> middlewares);
    
    void start() override;
    void handle_request(Request& req, Response& res) override;
    void send_response(Response& res) override;
    void close() override;
    
    bool supports_websocket() const override { return true; }
    void send_ws_message(const std::string& message) override;

private:
    void do_read_header();
    void do_read_payload(size_t length);
    void do_write_next();
    void handle_close();
    
    std::shared_ptr<Session> session_;
    Route& router_;
    std::vector<std::shared_ptr<IMiddleware>> middlewares_;
    
    char ws_header_[2];
    std::string ws_payload_;
    WebSocketRule* ws_rule_ = nullptr;
    std::vector<std::string> ws_write_queue_;
    bool ws_is_closed_ = false;
    std::mutex ws_write_mutex_;
};

} // namespace websocket
} // namespace crow