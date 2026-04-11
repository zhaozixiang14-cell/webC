#pragma once
#include "../ProtocolHandler.h"
#include "../Parse.h"
#include <asio/ssl.hpp>
#include <fstream>
#include <memory>

namespace crow {

class Session;

namespace http1 {

class Http1Handler : public ProtocolHandler {
public:
    Http1Handler(std::shared_ptr<Session> session, Route& router, 
                 std::vector<std::shared_ptr<IMiddleware>> middlewares);
    
    void start() override;
    void handle_request(Request& req, Response& res) override;
    void send_response(Response& res) override;
    void close() override;

private:
    void do_read();
    void do_write(Request& req, Response& res);
    void do_write_file(bool keep_alive);
    void parse_and_handle();
    
    std::shared_ptr<Session> session_;
    Route& router_;
    std::vector<std::shared_ptr<IMiddleware>> middlewares_;
    
    enum { max_buffer_length = 4096 };
    char buffer_[max_buffer_length] = { 0 };
    std::string read_buffer_;
    
    std::shared_ptr<std::ifstream> ifs_;
    char file_buffer_[32768];
};

} // namespace http1
} // namespace crow