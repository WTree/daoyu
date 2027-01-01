#pragma once

#include <stdexcept>
#include <string>
#include <string_view>

inline void check(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

template<class Action>
void expectError(Action action, std::string_view expected) {
    try {
        action();
    } catch (const std::runtime_error& error) {
        if (std::string_view(error.what()).find(expected) != std::string_view::npos) return;
        throw;
    }
    throw std::runtime_error("Expected diagnostic: " + std::string(expected));
}
