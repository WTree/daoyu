#include "daoyu/runtime.hpp"

#define PCRE2_CODE_UNIT_WIDTH 8
#include <pcre2.h>

namespace daoyu {
namespace {

std::string regexError(int code) {
    PCRE2_UCHAR message[256];
    if (pcre2_get_error_message(code, message, sizeof(message)) < 0) return std::to_string(code);
    return reinterpret_cast<const char*>(message);
}

Value searchRegex(const Call& call) {
    if (call.arguments.size() != 2) call.pos.fail("用法：律(文本, 模式)");
    if (call.options.size() > 1) call.pos.fail("律：查和换只能指定一项，不能重复");
    const std::string* replacement = nullptr;
    bool first = false, all = false;
    if (!call.options.empty()) {
        const auto& option = call.options.front();
        const auto* value = option.value ? std::get_if<std::string>(&*option.value) : nullptr;
        if (!value) option.pos.fail("律：查和换需要字符串");
        if (option.name == "换") replacement = value;
        else if (option.name == "查") {
            first = *value == "首";
            all = *value == "全";
            if (!first && !all) option.pos.fail("律：查只能是「首」或「全」");
        } else option.pos.fail("律：未知选项「" + option.name + "」");
    }
    const auto* text = std::get_if<std::string>(&call.arguments[0]);
    const auto* pattern = std::get_if<std::string>(&call.arguments[1]);
    if (!text || !pattern) call.pos.fail("律：文本和模式都需要字符串");
    int error = 0;
    PCRE2_SIZE offset = 0;
    std::unique_ptr<pcre2_code, decltype(&pcre2_code_free)> code(
        pcre2_compile(reinterpret_cast<PCRE2_SPTR>(pattern->data()), pattern->size(),
                      PCRE2_UTF | PCRE2_UCP, &error, &offset, nullptr), pcre2_code_free);
    if (!code) {
        call.pos.fail("律：正则模式错误，字节偏移 " + std::to_string(offset) + "，" + regexError(error));
    }
    std::unique_ptr<pcre2_match_data, decltype(&pcre2_match_data_free)> data(
        pcre2_match_data_create(1, nullptr), pcre2_match_data_free);
    std::unique_ptr<pcre2_match_context, decltype(&pcre2_match_context_free)> context(
        pcre2_match_context_create(nullptr), pcre2_match_context_free);
    if (!data || !context) call.pos.fail("律：无法分配匹配内存");
    pcre2_set_match_limit(context.get(), 1000000);
    pcre2_set_depth_limit(context.get(), 1000);
    const auto subject = reinterpret_cast<PCRE2_SPTR>(text->data());
    if (replacement) {
        std::string output(text->size() + 1, '\0');
        PCRE2_SIZE size = output.size();
        auto substitute = [&] {
            return pcre2_substitute(code.get(), subject, text->size(), 0,
                PCRE2_SUBSTITUTE_GLOBAL | PCRE2_SUBSTITUTE_OVERFLOW_LENGTH, nullptr, context.get(),
                reinterpret_cast<PCRE2_SPTR>(replacement->data()), replacement->size(),
                reinterpret_cast<PCRE2_UCHAR*>(output.data()), &size);
        };
        int result = substitute();
        if (result == PCRE2_ERROR_NOMEMORY && size > output.size()) {
            output.resize(size);
            result = substitute();
        }
        if (result < 0) call.pos.fail("律：替换失败，" + regexError(result));
        output.resize(size);
        return output;
    }
    auto matches = all ? Array::create() : nullptr;
    offset = 0;
    uint32_t flags = 0;
    while (true) {
        const int result = pcre2_match(code.get(), subject, text->size(), offset, flags, data.get(), context.get());
        if (result == PCRE2_ERROR_NOMATCH) {
            if (!flags || offset == text->size()) break;
            // Retry a nonempty alternative before advancing one UTF-8 character.
            do { ++offset; } while (offset < text->size() && (subject[offset] & 0xc0) == 0x80);
            flags = 0;
            continue;
        }
        if (result < 0) call.pos.fail("律：正则匹配失败，" + regexError(result));
        if (!first && !all) return true;
        const auto* range = pcre2_get_ovector_pointer(data.get());
        if (range[0] > range[1] || range[1] < offset) call.pos.fail("律：无效匹配范围");
        auto match = text->substr(range[0], range[1] - range[0]);
        if (first) return match;
        matches->elements.emplace_back(std::move(match));
        offset = range[1];
        flags = range[0] == range[1] ? PCRE2_ANCHORED | PCRE2_NOTEMPTY_ATSTART : 0;
    }
    if (all) return matches;
    if (first) return {};
    return false;
}

}

void registerRegex(Builtins& functions) {
    const Builtin regex{searchRegex, {"文本", "模式"}, true};
    for (const auto* name : {"正则", "reg", "律"}) functions.emplace(name, regex);
}

} // namespace daoyu
