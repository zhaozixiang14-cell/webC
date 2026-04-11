#pragma once
#include <memory>
#include <string>
#include <vector>
#include <functional>
#include "Route.h"
#include "Middleware.h"

namespace crow {

class Session;
class Request;
class Response;

class ProtocolHandler {
public:
    virtual ~ProtocolHandler() = default;
    
    virtual void start() = 0;
    virtual void handle_request(Request& req, Response& res) = 0;
    virtual void send_response(Response& res) = 0;
    virtual void close() = 0;
    
    virtual bool supports_websocket() const { return false; }
    virtual void send_ws_message(const std::string& message) {}
};

enum class ProtocolType {
    HTTP_1_0,
    HTTP_1_1,
    HTTP_2_0,
    WEBSOCKET
};

class ProtocolHandlerFactory {
public:
    static std::unique_ptr<ProtocolHandler> create_handler(
        ProtocolType type,
        std::shared_ptr<Session> session,
        Route& router,
        std::vector<std::shared_ptr<IMiddleware>> middlewares
    );
};

} // namespace crow