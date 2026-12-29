#ifndef GLIA_UTIL_HTTP_CLIENT_H
#define GLIA_UTIL_HTTP_CLIENT_H

#include <string>
#include <utility>
#include <vector>

// Plain HTTP/1.1 to a server on this machine or the network, one request per connection, as a
// TissDB server answers them. No TLS.
namespace glia::util::http {

struct Response {
    std::string problem;  // why there is no answer, or ""
    int status = 0;
    std::string body;
};

struct Request {
    std::string host = "127.0.0.1";
    int port = 0;
    std::string method = "GET";
    std::string path = "/";
    std::string body;
    std::vector<std::pair<std::string, std::string>> headers;
    int timeoutMs = 10000;
};

Response send(const Request& request);

}

#endif
