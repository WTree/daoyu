#include "read_content.hpp"

#include <curl/curl.h>

#include <array>
#include <cerrno>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <system_error>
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

struct Header {
    std::string name;
    std::string value;
    Position pos;
};

struct Request {
    std::string address;
    bool post = false;
    std::string body;
    std::vector<Header> headers;
};

std::string lowercase(std::string text) {
    for (auto& ch : text) {
        if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
    }
    return text;
}

std::string fieldText(const Field& field) {
    if (std::holds_alternative<std::monostate>(field.value)) field.pos.fail("字段值不能是「无」");
    if (std::holds_alternative<Reference>(field.value) ||
        std::holds_alternative<std::shared_ptr<const Array>>(field.value) ||
        std::holds_alternative<std::shared_ptr<const Object>>(field.value) ||
        std::holds_alternative<std::shared_ptr<PluginHandle>>(field.value) ||
        std::holds_alternative<std::shared_ptr<Task>>(field.value) ||
        std::holds_alternative<std::shared_ptr<ThreadPool>>(field.value)) {
        field.pos.fail("字段值需要字符串、数字或布尔值");
    }
    return display(field.value);
}

std::string encode(std::string_view text, bool form) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (const unsigned char ch : text) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' || ch == '.' || ch == '~') {
            result += ch;
        } else if (form && ch == ' ') {
            result += '+';
        } else {
            result += '%';
            result += hex[ch >> 4];
            result += hex[ch & 15];
        }
    }
    return result;
}

std::string encodeFields(const Option& option, bool form) {
    std::string result;
    for (const auto& field : option.fields) {
        if (field.name.empty()) field.pos.fail("参数名不能为空");
        if (!result.empty()) result += '&';
        result += encode(field.name, form);
        result += '=';
        result += encode(fieldText(field), form);
    }
    return result;
}

void addQuery(std::string& address, const std::string& query) {
    if (query.empty()) return;
    const auto end = address.find('#');
    const auto offset = end == std::string::npos ? address.size() : end;
    const auto question = address.find('?');
    const char* separator = "?";
    if (question < offset) separator = (question + 1 == offset || address[offset - 1] == '&') ? "" : "&";
    address.insert(offset, separator + query);
}

Request makeRequest(const Call& call, const std::string& address) {
    Request request{address, false, {}, {}};
    const Option* method = nullptr;
    const Option* query = nullptr;
    const Option* headers = nullptr;
    const Option* body = nullptr;
    const Option* form = nullptr;
    const auto set = [](const Option*& slot, const Option& option, bool scalar) {
        if (slot) option.pos.fail("取：选项「" + option.name + "」重复");
        if (scalar != option.value.has_value()) {
            option.pos.fail("取：「" + option.name + "」需要" + (scalar ? "字符串" : "「{键 -> 值}」"));
        }
        slot = &option;
    };
    for (const auto& option : call.options) {
        const auto& name = option.name;
        if (name == "首" || name == "请求头" || name == "header") {
            if (headers) option.pos.fail("请求头只能指定一次");
            set(headers, option, false);
        }
        else if (name == "方法" || name == "method") set(method, option, true);
        else if (name == "参数" || name == "query") set(query, option, false);
        else if (name == "正文" || name == "体" || name == "body") set(body, option, true);
        else if (name == "表单" || name == "form") set(form, option, false);
        else option.pos.fail("取：未知选项「" + name + "」，选项应为方法、参数、请求头、正文或表单");
    }
    if (method) {
        const auto* value = std::get_if<std::string>(&*method->value);
        if (!value) method->pos.fail("取：方法需要字符串「GET」或「POST」");
        const auto verb = lowercase(*value);
        if (verb != "get" && verb != "post") method->pos.fail("取：只支持 GET 和 POST");
        request.post = verb == "post";
    }
    if (body && form) form->pos.fail("取：正文和表单只能指定一种");
    if (!request.post && (body || form)) {
        (body ? body : form)->pos.fail("取：正文和表单需要指定方法: \"POST\"");
    }
    if (query) addQuery(request.address, encodeFields(*query, false));
    if (body) {
        const auto* text = std::get_if<std::string>(&*body->value);
        if (!text) body->pos.fail("取：正文需要字符串");
        request.body = *text;
    } else if (form) {
        request.body = encodeFields(*form, true);
    }
    bool contentType = false;
    if (headers) {
        for (const auto& field : headers->fields) {
            const auto name = lowercase(field.name);
            if (name == "content-type") contentType = true;
            if (request.post && (name == "content-length" || name == "transfer-encoding")) {
                field.pos.fail("取：POST 的正文长度由解释器设置");
            }
            request.headers.push_back({field.name, fieldText(field), field.pos});
        }
    }
    if (body && !contentType) {
        request.headers.push_back({"Content-Type", "text/plain; charset=utf-8", body->pos});
    }
    return request;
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

[[noreturn]] void connectionError(CURL* handle, CURLcode status, const std::string& address, Position pos) {
    long errorNumber = 0;
    curl_easy_getinfo(handle, CURLINFO_OS_ERRNO, &errorNumber);
    const auto endpoint = origin(address, pos);
    const auto target = endpoint[1] + ":" + endpoint[2];
    if (status == CURLE_COULDNT_RESOLVE_HOST) pos.fail("取：无法解析主机名「" + endpoint[1] + "」");
    if (status == CURLE_COULDNT_RESOLVE_PROXY) pos.fail("取：无法解析代理主机名，请检查代理配置");
    if (status == CURLE_OPERATION_TIMEDOUT) pos.fail("取：请求「" + target + "」超时");
    std::string reason;
    if (errorNumber == ECONNREFUSED) reason = "连接被拒绝";
    else if (errorNumber == ETIMEDOUT) reason = "连接超时";
    else if (errorNumber == ENETUNREACH) reason = "网络不可达";
    else if (errorNumber == EHOSTUNREACH) reason = "主机不可达";
    else if (errorNumber) reason = std::system_category().message(static_cast<int>(errorNumber));
    else reason = "无法建立连接";
    if (errorNumber) reason += "（系统错误 " + std::to_string(errorNumber) + "）";
    pos.fail("取：连接「" + target + "」失败，" + reason + "。请检查网络或代理设置");
}

std::string readURL(const Request& request, Position pos) {
    const auto& address = request.address;
    static const CurlLibrary library;
    if (library.status != CURLE_OK) pos.fail("取：无法初始化网络库");

    Content content;
    auto fields = makeHeaders(request.headers);
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> handle(curl_easy_init(), curl_easy_cleanup);
    if (!handle) pos.fail("取：无法创建请求");
    const auto set = [&](CURLoption option, auto value) {
        if (curl_easy_setopt(handle.get(), option, value) != CURLE_OK) pos.fail("取：无法设置请求");
    };
    std::string currentAddress = address;
    set(CURLOPT_URL, currentAddress.c_str());
#if LIBCURL_VERSION_NUM >= 0x075500
    set(CURLOPT_PROTOCOLS_STR, "http,https,ftp,ftps,file");
    set(CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
#else
    set(CURLOPT_PROTOCOLS, CURLPROTO_HTTP | CURLPROTO_HTTPS | CURLPROTO_FTP | CURLPROTO_FTPS | CURLPROTO_FILE);
    set(CURLOPT_REDIR_PROTOCOLS, CURLPROTO_HTTP | CURLPROTO_HTTPS);
#endif
    set(CURLOPT_FOLLOWLOCATION, fields || request.post ? 0L : 1L);
    if (request.post) {
        set(CURLOPT_POST, 1L);
        set(CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(request.body.size()));
        set(CURLOPT_POSTFIELDS, request.body.data());
    }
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
        if (status != CURLE_OK || !fields || request.post) break;
        char* next = nullptr;
        curl_easy_getinfo(handle.get(), CURLINFO_REDIRECT_URL, &next);
        if (!next) break;
        if (redirects >= 5) pos.fail("取：重定向次数超过 5 次");
        if (origin(address, pos) != origin(next, pos)) pos.fail("取：带请求头时不能跨站重定向");
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - std::chrono::steady_clock::now()).count();
        if (remaining <= 0) pos.fail("取：请求超时");
        set(CURLOPT_TIMEOUT_MS, static_cast<long>(remaining));
        currentAddress = next;
        set(CURLOPT_URL, currentAddress.c_str());
        content.bytes.clear();
    }
    if (content.tooLarge || status == CURLE_FILESIZE_EXCEEDED) pos.fail("取：内容超过 16 MiB");
    if (status == CURLE_UNSUPPORTED_PROTOCOL) pos.fail("取：不支持该地址协议");
    if (status == CURLE_URL_MALFORMAT) pos.fail("取：地址格式错误");
    if (status == CURLE_COULDNT_CONNECT || status == CURLE_COULDNT_RESOLVE_HOST ||
        status == CURLE_COULDNT_RESOLVE_PROXY || status == CURLE_OPERATION_TIMEDOUT) {
        connectionError(handle.get(), status, currentAddress, pos);
    }
    if (status == CURLE_FILE_COULDNT_READ_FILE) pos.fail("取：无法读取本地文件");
    if (status == CURLE_REMOTE_FILE_NOT_FOUND) pos.fail("取：远程文件不存在");
    if (status != CURLE_OK) pos.fail(std::string("取：请求失败，") + curl_easy_strerror(status));

    long response = 0;
    curl_easy_getinfo(handle.get(), CURLINFO_RESPONSE_CODE, &response);
    if (request.post && response >= 300 && response < 400) {
        pos.fail("取：POST 收到重定向 " + std::to_string(response) + "，请直接使用目标地址");
    }
    if (response != 0 && (response < 200 || response >= 300)) {
        pos.fail("取：服务器返回状态码 " + std::to_string(response));
    }
    return std::move(content.bytes);
}

} // namespace

Value fetch(const Call& call) {
    if (call.arguments.size() != 1) call.pos.fail("「取」需要一个地址");
    const auto* text = std::get_if<std::string>(&call.arguments.front());
    if (!text) call.pos.fail("「取」的地址需要是字符串");
    const auto& address = *text;
    const auto pos = call.pos;
    if (address.empty() || address.find('\0') != std::string::npos) pos.fail("取：地址无效");
    const auto separator = address.find("://");
    const bool local = separator == std::string::npos || address.find('/') < separator;
    if (!call.options.empty()) {
        const auto scheme = lowercase(address.substr(0, separator));
        if (local || (scheme != "http" && scheme != "https")) pos.fail("取：请求选项只适用于 HTTP 和 HTTPS");
    }
    if (local) return readFile(address, pos);
    return readURL(makeRequest(call, address), pos);
}

} // namespace daoyu
