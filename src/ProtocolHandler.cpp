#include "../include/ProtocolHandler.h"
#include "../include/http1/Http1Handler.h"
#include "../include/http2/Http2Handler.h"
#include "../include/websocket/WebSocketHandler.h"
#include "../include/Session.h"

namespace crow {

std::unique_ptr<ProtocolHandler> ProtocolHandlerFactory::create_handler(
    ProtocolType type,
    std::shared_ptr<Session> session,
    Route& router,
    std::vector<std::shared_ptr<IMiddleware>> middlewares) {
    
    switch (type) {
        case ProtocolType::HTTP_1_0:
        case ProtocolType::HTTP_1_1:
            return std::make_unique<http1::Http1Handler>(session, router, std::move(middlewares));
        
        case ProtocolType::HTTP_2_0:
            return std::make_unique<http2::Http2Handler>(session, router, std::move(middlewares));
        
        case ProtocolType::WEBSOCKET:
            return std::make_unique<websocket::WebSocketHandler>(session, router, std::move(middlewares));
        
        default:
            return nullptr;
    }
}

} // namespace crow