#include "http_files.hpp"

#include <algorithm>
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace daoyu::http_server {
namespace {
using boost::beast::http::status;
using boost::beast::file_posix;

Resource fileError(int error) {
    if (error == ENOENT || error == ENOTDIR) return Resource(status::not_found, "文件不存在\n");
    if (error == EACCES || error == ELOOP || error == EPERM) return Resource(status::forbidden, "禁止访问\n");
    return Resource(status::internal_server_error, "读取文件失败\n");
}

int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::string encode(std::string_view name) {
    const char hex[] = "0123456789ABCDEF";
    std::string result;
    for (unsigned char c : name) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            result += c;
        } else {
            result += '%';
            result += hex[c >> 4];
            result += hex[c & 15];
        }
    }
    return result;
}

std::string escape(std::string_view name) {
    std::string result;
    for (char c : name) {
        if (c == '&') result += "&amp;";
        else if (c == '<') result += "&lt;";
        else if (c == '>') result += "&gt;";
        else result += c;
    }
    return result;
}

bool privateConfig(std::string_view name) {
    // macOS volumes are commonly case-insensitive.
    constexpr std::string_view config = ".env.mysql";
    return name.size() == config.size() && std::equal(name.begin(), name.end(), config.begin(),
        [](char c, char expected) { return (c >= 'A' && c <= 'Z' ? c + 'a' - 'A' : c) == expected; });
}

Resource listing(int fd, bool nested) {
    std::unique_ptr<DIR, decltype(&closedir)> dir(fdopendir(fd), closedir);
    if (!dir) {
        const int error = errno;
        close(fd);
        return fileError(error);
    }
    std::vector<std::string> names;
    for (;;) {
        errno = 0;
        const auto* entry = readdir(dir.get());
        if (!entry) {
            if (errno) return fileError(errno);
            break;
        }
        std::string name = entry->d_name;
        if (name == "." || name == ".." || privateConfig(name)) continue;
        struct stat info{};
        if (fstatat(fd, name.c_str(), &info, AT_SYMLINK_NOFOLLOW) != 0) continue;
        if (S_ISDIR(info.st_mode)) name += '/';
        else if (!S_ISREG(info.st_mode)) continue;
        names.push_back(std::move(name));
    }
    std::sort(names.begin(), names.end());
    Resource result(status::ok);
    result.type = "text/html; charset=utf-8";
    result.body = "<!doctype html><meta charset=utf-8><title>目录</title><h1>目录</h1><ul>";
    if (nested) result.body += "<li><a href=\"../\">上一级</a></li>";
    for (const auto& name : names) {
        auto link = encode(name);
        if (name.back() == '/') link.replace(link.size() - 3, 3, "/");
        result.body += "<li><a href=\"" + link + "\">" + escape(name) + "</a></li>";
    }
    result.body += "</ul>";
    return result;
}

std::string contentType(std::string_view name) {
    const auto dot = name.rfind('.');
    if (dot == name.npos) return "application/octet-stream";
    std::string ext(name.substr(dot));
    for (char& c : ext) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    if (ext == ".html" || ext == ".htm") return "text/html; charset=utf-8";
    if (ext == ".css") return "text/css; charset=utf-8";
    if (ext == ".js" || ext == ".mjs") return "text/javascript; charset=utf-8";
    if (ext == ".json") return "application/json";
    if (ext == ".txt" || ext == ".md" || ext == ".法" || ext == ".道") return "text/plain; charset=utf-8";
    if (ext == ".png") return "image/png";
    if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
    if (ext == ".gif") return "image/gif";
    if (ext == ".svg") return "image/svg+xml";
    if (ext == ".webp") return "image/webp";
    if (ext == ".pdf") return "application/pdf";
    if (ext == ".wasm") return "application/wasm";
    return "application/octet-stream";
}

Resource regular(file_posix file, std::string_view name) {
    struct stat info{};
    if (fstat(file.native_handle(), &info) != 0) return fileError(errno);
    if (!S_ISREG(info.st_mode)) return Resource(status::forbidden, "只允许读取普通文件\n");
    Resource result(status::ok);
    result.type = contentType(name);
    result.size = static_cast<std::uint64_t>(info.st_size);
    result.file = std::move(file);
    return result;
}
}

Resource resolve(int root, std::string_view target) {
    const auto path = target.substr(0, target.find('?'));
    if (path.empty() || path.front() != '/') return Resource(status::bad_request, "无效路径\n");
    std::string decoded;
    for (std::size_t i = 1; i < path.size(); ++i) {
        char c = path[i];
        if (c == '%') {
            if (i + 2 >= path.size()) return Resource(status::bad_request, "路径编码错误\n");
            const int high = hexDigit(path[i + 1]), low = hexDigit(path[i + 2]);
            if (high < 0 || low < 0) return Resource(status::bad_request, "路径编码错误\n");
            c = static_cast<char>(high * 16 + low);
            i += 2;
        }
        if (c == '\0' || c == '\\') return Resource(status::bad_request, "无效路径\n");
        decoded += c;
    }

    // Resolve each component relative to a pinned directory descriptor. A rename
    // or symlink replacement cannot redirect a later open outside the root.
    constexpr int flags = O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK;
    file_posix current;
    current.native_handle(openat(root, ".", flags | O_DIRECTORY));
    if (!current.is_open()) return fileError(errno);
    std::string name;
    std::string location = "/";
    std::size_t start = 0;
    while (start < decoded.size()) {
        const auto end = decoded.find('/', start);
        name = decoded.substr(start, end - start);
        start = end == std::string::npos ? decoded.size() : end + 1;
        if (name.empty() || name == ".") continue;
        if (name == "..") return Resource(status::forbidden, "禁止跨目录访问\n");
        if (privateConfig(name)) return fileError(ENOENT);
        const int next = openat(current.native_handle(), name.c_str(), flags);
        if (next < 0) return fileError(errno);
        current.native_handle(next);
        location += encode(name) + "/";
    }
    struct stat info{};
    if (fstat(current.native_handle(), &info) != 0) return fileError(errno);
    if (!S_ISDIR(info.st_mode)) {
        if (path.back() == '/') return fileError(ENOTDIR);
        return regular(std::move(current), name);
    }
    if (path.back() != '/') {
        Resource redirect(status::moved_permanently);
        redirect.location = location;
        if (path.size() < target.size()) redirect.location += target.substr(path.size());
        return redirect;
    }
    const int index = openat(current.native_handle(), "index.html", flags);
    if (index >= 0) {
        current.native_handle(index);
        return regular(std::move(current), "index.html");
    }
    if (errno != ENOENT) return fileError(errno);
    const int fd = dup(current.native_handle());
    if (fd < 0) return fileError(errno);
    return listing(fd, location != "/");
}
}
