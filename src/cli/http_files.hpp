#pragma once

#include <boost/beast/core/file_posix.hpp>
#include <boost/beast/http/status.hpp>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace daoyu::http_server {

struct Resource {
    boost::beast::http::status status;
    std::string type = "text/plain; charset=utf-8";
    std::string body;
    std::string location;
    boost::beast::file_posix file;
    std::uint64_t size = 0;

    explicit Resource(boost::beast::http::status code, std::string text = {})
        : status(code), body(std::move(text)) {}
};

Resource resolve(int root, std::string_view target);

}
