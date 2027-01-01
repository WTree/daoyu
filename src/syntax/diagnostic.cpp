#include "daoyu/syntax.hpp"

namespace daoyu {

Diagnostic::Diagnostic(Position pos, const std::string& message)
    : std::runtime_error("第 " + std::to_string(pos.line) + " 行，第 " +
                         std::to_string(pos.column) + " 列：" + message), pos(pos) {}

void Position::fail(const std::string& message) const {
    throw Diagnostic(*this, message);
}

std::string Diagnostic::render(std::string_view source) const {
    if (source.substr(0, 3) == "\xef\xbb\xbf") source.remove_prefix(3);
    for (std::size_t row = 1; row < pos.line; ++row) {
        const auto newline = source.find('\n');
        if (newline == std::string_view::npos) return what();
        source.remove_prefix(newline + 1);
    }
    auto line = source.substr(0, source.find('\n'));
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    std::string padding;
    std::size_t column = 1;
    for (const unsigned char byte : line) {
        if ((byte & 0xc0) == 0x80) continue;
        if (column++ >= pos.column) break;
        if (byte == '\t') padding += '\t';
        else padding += byte >= 0xe0 ? "  " : " ";
    }
    return std::string(what()) + "\n  " + std::string(line) + "\n  " + padding + "^";
}

} // namespace daoyu
