#include "../../include/http1/Http1Handler.h"
#include "../../include/Session.h"
#include "../../include/Request.h"
#include "../../include/Response.h"
#include "../../include/util.h"
#include <sstream>

namespace crow {
namespace http1 {

Http1Handler::Http1Handler(std::shared_ptr<Session> session, Route& router,
                           std::vector<std::shared_ptr<IMiddleware>> middlewares)
    : session_(session), router_(router), middlewares_(std::move(middlewares)) {}

void Http1Handler::start() {
    do_read();
}

void Http1Handler::do_read() {
    session_->get_socket().async_read_some(asio::buffer(buffer_, max_buffer_length),
        [this, self = session_](const asio::error_code& ec, size_t bytes_transferred) {
            if (!ec) {
                read_buffer_.append(buffer_, bytes_transferred);
                parse_and_handle();
            } else {
                close();
            }
        });
}

void Http1Handler::parse_and_handle() {
    size_t pos = read_buffer_.find("\r\n\r\n");
    if (pos == std::string::npos) {
        do_read();
        return;
    }

    std::string request_data = read_buffer_.substr(0, pos);
    read_buffer_ = read_buffer_.substr(pos + 4);

    Request req;
    if (!parse_request(request_data, req)) {
        Response res;
        res.status = HttpStatus::BAD_REQUEST;
        res.body = "Bad Request";
        send_response(res);
        return;
    }

    size_t content_length = 0;
    auto it = req.headers.find("content-length");
    if (it != req.headers.end()) {
        content_length = std::stoull(it->second);
    }

    if (read_buffer_.size() < content_length) {
        do_read();
        return;
    }

    if (content_length > 0) {
        req.body = read_buffer_.substr(0, content_length);
        read_buffer_ = read_buffer_.substr(content_length);
    }

    Response res;
    handle_request(req, res);
}

void Http1Handler::handle_request(Request& req, Response& res) {
    for (auto& mw : middlewares_) {
        mw->before_handle(req, res);
    }

    auto handler = router_.match(req);
    if (handler) {
        handler(req, res);
    } else {
        res.status = HttpStatus::NOT_FOUND;
        res.body = "404 Not Found";
    }

    for (auto it = middlewares_.rbegin(); it != middlewares_.rend(); ++it) {
        (*it)->after_handle(req, res);
    }

    send_response(res);
}

void Http1Handler::send_response(Response& res) {
    if (!res.file_path.empty()) {
        std::ifstream ifs(res.file_path, std::ios::binary);
        if (ifs) {
            ifs.seekg(0, std::ios::end);
            size_t size = ifs.tellg();
            ifs.seekg(0, std::ios::beg);
            
            res.headers["Content-Length"] = std::to_string(size);
            res.headers["Content-Type"] = get_mime_type(res.file_path);
            
            std::string response = res.to_string();
            Request dummy_req;
            asio::async_write(session_->get_socket(), asio::buffer(response),
                [this, self = session_, file_path = res.file_path, dummy_req](const asio::error_code& ec, size_t) {
                    if (!ec) {
                        ifs_ = std::make_shared<std::ifstream>(file_path, std::ios::binary);
                        do_write_file(false);
                    }
                });
        } else {
            res.status = HttpStatus::INTERNAL_SERVER_ERROR;
            res.body = "Internal Server Error";
            Request dummy_req;
            do_write(dummy_req, res);
        }
    } else {
        Request dummy_req;
        do_write(dummy_req, res);
    }
}

void Http1Handler::do_write(Request& req, Response& res) {
    std::string response = res.to_string();
    asio::async_write(session_->get_socket(), asio::buffer(response),
        [this, self = session_, keep_alive = res.headers.count("Connection") && 
         res.headers["Connection"] == "keep-alive"](const asio::error_code& ec, size_t) {
            if (!ec) {
                if (keep_alive) {
                    start();
                } else {
                    close();
                }
            } else {
                close();
            }
        });
}

void Http1Handler::do_write_file(bool keep_alive) {
    ifs_->read(file_buffer_, sizeof(file_buffer_));
    size_t bytes_read = ifs_->gcount();
    
    asio::async_write(session_->get_socket(), asio::buffer(file_buffer_, bytes_read),
        [this, self = session_, keep_alive](const asio::error_code& ec, size_t) {
            if (!ec && !ifs_->eof()) {
                do_write_file(keep_alive);
            } else {
                ifs_.reset();
                if (keep_alive) {
                    start();
                } else {
                    close();
                }
            }
        });
}

void Http1Handler::close() {
    try {
        asio::error_code ec;
        session_->get_socket().lowest_layer().close(ec);
    } catch (...) {}
}

} // namespace http1
} // namespace crow