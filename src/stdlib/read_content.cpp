#include "read_content.hpp"

#include <curl/curl.h>

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <unordered_set>
#include <utility>

namespace daoyu {
namespace {

constexpr std::size_t maxBytes = 16 * 1024 * 1024;

struct Content {
    std::string bytes;
    bool tooLarge = false;

    bool append(const char* data, std::size_t length) {
        if (length > maxBytes - bytes.size()) {
            tooLarge = true;
            return false;
        }
        bytes.append(data, length);
        return true;
    }
};

std::string readFile(const std::string& path, Position pos) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error)) pos.fail("取：本地文件不存在或不是普通文件");
    std::ifstream input(path, std::ios::binary);
    if (!input) pos.fail("取：无法打开本地文件");
    Content content;
    std::array<char, 16384> buffer;
    while (input) {
        input.read(buffer.data(), buffer.size());
        if (!content.append(buffer.data(), input.gcount())) pos.fail("取：内容超过 16 MiB");
    }
    if (input.bad() || !input.eof()) pos.fail("取：读取本地文件失败");
    return std::move(content.bytes);
}

std::size_t receive(char* data, std::size_t size, std::size_t count, void* context) noexcept {
    auto& content = *static_cast<Content*>(context);
    const auto length = size * count;
    try {
        return content.append(data, length) ? length : 0;
    } catch (...) {
        // A C callback cannot propagate a C++ exception.
        return 0;
    }
}

struct CurlLibrary {
    CURLcode status = curl_global_init(CURL_GLOBAL_DEFAULT);
    ~CurlLibrary() {
        if (status == CURLE_OK) curl_global_cleanup();
    }
};

std::string lowercase(std::string text) {
    for (auto& ch : text) {
        if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
    }
    return text;
}

using HeaderList = std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)>;

HeaderList makeHeaders(const std::vector<Header>& headers) {
    HeaderList list(nullptr, curl_slist_free_all);
    std::unordered_set<std::string> names;
    for (const auto& field : headers) {
        constexpr auto allowed = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789!#$%&'*+-.^_`|~";
        if (field.name.empty() || field.name.find_first_not_of(allowed) != std::string::npos) {
            field.pos.fail("请求头名称无效");
        }
        if (!names.insert(lowercase(field.name)).second) field.pos.fail("请求头名称重复");
        for (unsigned char ch : field.value) {
            if ((ch < 32 && ch != '\t') || ch == 127) field.pos.fail("请求头的值不能包含换行或控制字符");
        }
        // libcurl interprets a trailing colon as a request to remove the field.
        const auto line = field.value.empty() ? field.name + ";" : field.name + ": " + field.value;
        auto* next = curl_slist_append(list.get(), line.c_str());
        if (!next) field.pos.fail("无法创建请求头");
        list.release();
        list.reset(next);
    }
    return list;
}

std::array<std::string, 3> origin(const std::string& address, Position pos) {
    std::unique_ptr<CURLU, decltype(&curl_url_cleanup)> url(curl_url(), curl_url_cleanup);
    if (!url || curl_url_set(url.get(), CURLUPART_URL, address.c_str(), 0) != CURLUE_OK) {
        pos.fail("取：地址格式错误");
    }
    const auto part = [&](CURLUPart key) {
        char* raw = nullptr;
        if (curl_url_get(url.get(), key, &raw, CURLU_DEFAULT_PORT) != CURLUE_OK) pos.fail("取：地址格式错误");
        std::unique_ptr<char, decltype(&curl_free)> value(raw, curl_free);
        return lowercase(value.get());
    };
    return {part(CURLUPART_SCHEME), part(CURLUPART_HOST), part(CURLUPART_PORT)};
}

std::string readURL(const std::string& address, Position pos, const std::vector<Header>& headers) {
    static const CurlLibrary library;
    if (library.status != CURLE_OK) pos.fail("取：无法初始化网络库");

    Content content;
    auto fields = makeHeaders(headers);
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> handle(curl_easy_init(), curl_easy_cleanup);
    if (!handle) pos.fail("取：无法创建请求");
    const auto set = [&](CURLoption option, auto value) {
        if (curl_easy_setopt(handle.get(), option, value) != CURLE_OK) pos.fail("取：无法设置请求");
    };
    set(CURLOPT_URL, address.c_str());
#if LIBCURL_VERSION_NUM >= 0x075500
    set(CURLOPT_PROTOCOLS_STR, "http,https,ftp,ftps,file");
    set(CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
#else
    set(CURLOPT_PROTOCOLS, CURLPROTO_HTTP | CURLPROTO_HTTPS | CURLPROTO_FTP | CURLPROTO_FTPS | CURLPROTO_FILE);
    set(CURLOPT_REDIR_PROTOCOLS, CURLPROTO_HTTP | CURLPROTO_HTTPS);
#endif
    set(CURLOPT_FOLLOWLOCATION, fields ? 0L : 1L);
    if (fields) {
        set(CURLOPT_HTTPHEADER, fields.get());
        set(CURLOPT_HEADEROPT, CURLHEADER_SEPARATE);
    }
    set(CURLOPT_MAXREDIRS, 5L);
    set(CURLOPT_CONNECTTIMEOUT, 10L);
    set(CURLOPT_TIMEOUT, 30L);
    set(CURLOPT_NOSIGNAL, 1L);
    set(CURLOPT_MAXFILESIZE_LARGE, static_cast<curl_off_t>(maxBytes));
    set(CURLOPT_ACCEPT_ENCODING, "");
    set(CURLOPT_WRITEFUNCTION, &receive);
    set(CURLOPT_WRITEDATA, &content);

    // Custom headers must stay on the original scheme, host and port.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    CURLcode status;
    for (int redirects = 0; ; ++redirects) {
        status = curl_easy_perform(handle.get());
        if (status != CURLE_OK || !fields) break;
        char* next = nullptr;
        curl_easy_getinfo(handle.get(), CURLINFO_REDIRECT_URL, &next);
        if (!next) break;
        if (redirects >= 5) pos.fail("取：重定向次数超过 5 次");
        if (origin(address, pos) != origin(next, pos)) pos.fail("取：带请求头时不能跨站重定向");
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - std::chrono::steady_clock::now()).count();
        if (remaining <= 0) pos.fail("取：请求超时");
        set(CURLOPT_TIMEOUT_MS, static_cast<long>(remaining));
        set(CURLOPT_URL, next);
        content.bytes.clear();
    }
    if (content.tooLarge || status == CURLE_FILESIZE_EXCEEDED) pos.fail("取：内容超过 16 MiB");
    if (status == CURLE_UNSUPPORTED_PROTOCOL) pos.fail("取：不支持该地址协议");
    if (status == CURLE_URL_MALFORMAT) pos.fail("取：地址格式错误");
    if (status == CURLE_OPERATION_TIMEDOUT) pos.fail("取：请求超时");
    if (status == CURLE_FILE_COULDNT_READ_FILE) pos.fail("取：无法读取本地文件");
    if (status == CURLE_REMOTE_FILE_NOT_FOUND) pos.fail("取：远程文件不存在");
    if (status != CURLE_OK) pos.fail(std::string("取：请求失败，") + curl_easy_strerror(status));

    long response = 0;
    curl_easy_getinfo(handle.get(), CURLINFO_RESPONSE_CODE, &response);
    if (response != 0 && (response < 200 || response >= 300)) {
        pos.fail("取：服务器返回状态码 " + std::to_string(response));
    }
    return std::move(content.bytes);
}

} // namespace

std::string readContent(const std::string& address, Position pos, const std::vector<Header>& headers) {
    if (address.empty() || address.find('\0') != std::string::npos) pos.fail("取：地址无效");
    const auto separator = address.find("://");
    const bool local = separator == std::string::npos || address.find('/') < separator;
    if (!headers.empty()) {
        const auto scheme = lowercase(address.substr(0, separator));
        if (local || (scheme != "http" && scheme != "https")) pos.fail("取：请求头只适用于 HTTP 和 HTTPS");
    }
    if (local) return readFile(address, pos);
    return readURL(address, pos, headers);
}

} // namespace daoyu
