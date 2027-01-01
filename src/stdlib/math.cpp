#include "math.hpp"

#include <cmath>
#include <limits>
#include <stdexcept>

namespace daoyu {
namespace {

double number(const Call& call, size_t index) {
    const auto& value = call.arguments[index];
    if (const auto* real = std::get_if<double>(&value)) return *real;
    if (const auto* integer = std::get_if<Integer>(&value)) {
        const double result = integer->convert_to<double>();
        if (std::isfinite(result)) return result;
        call.pos.fail("第 " + std::to_string(index + 1) + " 个参数超出浮点数范围");
    }
    call.pos.fail("第 " + std::to_string(index + 1) + " 个参数需要数字");
}

int integerArgument(const Call& call, size_t index) {
    const auto* value = std::get_if<Integer>(&call.arguments[index]);
    if (!value || *value < std::numeric_limits<int>::min() || *value > std::numeric_limits<int>::max()) {
        call.pos.fail("第 " + std::to_string(index + 1) + " 个参数需要 int 范围内的整数");
    }
    return value->convert_to<int>();
}

template<class F>
void add(Builtins& functions, const char* name, std::vector<std::string> parameters, F operation) {
    const auto arity = parameters.size();
    functions.emplace(name, Builtin{[name, arity, operation](const Call& call) -> Value {
        if (call.arguments.size() != arity || !call.options.empty()) {
            call.pos.fail(std::string(name) + "：需要 " + std::to_string(arity) + " 个参数");
        }
        Value result;
        try {
            result = operation(call);
        } catch (const std::domain_error&) {
            call.pos.fail(std::string(name) + "：参数超出定义域");
        } catch (const std::overflow_error&) {
            call.pos.fail(std::string(name) + "：计算结果超出范围");
        }
        if (const auto* real = std::get_if<double>(&result); real && !std::isfinite(*real)) {
            call.pos.fail(std::string(name) + "：参数超出定义域或计算结果超出范围");
        }
        return result;
    }, std::move(parameters)});
}

#if defined(__cpp_lib_math_special_functions) && __cpp_lib_math_special_functions >= 201603L
unsigned degree(const Call& call, size_t index) {
    const auto value = integerArgument(call, index);
    if (value < 0 || value > 100000) call.pos.fail("阶数需要 0 到 100000 之间的整数");
    return static_cast<unsigned>(value);
}

void registerSpecialFunctions(Builtins& functions) {
    const auto polynomial = [&](const char* name, double (*fn)(unsigned, double)) {
        add(functions, name, {"n", "x"}, [fn](const Call& call) {
            return fn(degree(call, 0), number(call, 1));
        });
    };
    polynomial("legendre", std::legendre);
    polynomial("laguerre", std::laguerre);
    polynomial("hermite", std::hermite);
    polynomial("sph_bessel", std::sph_bessel);
    polynomial("sph_neumann", std::sph_neumann);

    const auto associated = [&](const char* name, double (*fn)(unsigned, unsigned, double)) {
        add(functions, name, {"n", "m", "x"}, [fn](const Call& call) {
            return fn(degree(call, 0), degree(call, 1), number(call, 2));
        });
    };
    associated("assoc_legendre", std::assoc_legendre);
    associated("assoc_laguerre", std::assoc_laguerre);
    associated("sph_legendre", std::sph_legendre);

    const auto single = [&](const char* name, double (*fn)(double)) {
        add(functions, name, {"x"}, [fn](const Call& call) { return fn(number(call, 0)); });
    };
    single("expint", std::expint);
    single("riemann_zeta", std::riemann_zeta);
    single("comp_ellint_1", std::comp_ellint_1);
    single("comp_ellint_2", std::comp_ellint_2);

    const auto pair = [&](const char* name, double (*fn)(double, double), std::vector<std::string> names) {
        add(functions, name, std::move(names), [fn](const Call& call) {
            return fn(number(call, 0), number(call, 1));
        });
    };
    pair("beta", std::beta, {"x", "y"});
    pair("cyl_bessel_j", std::cyl_bessel_j, {"nu", "x"});
    pair("cyl_bessel_i", std::cyl_bessel_i, {"nu", "x"});
    pair("cyl_bessel_k", std::cyl_bessel_k, {"nu", "x"});
    pair("cyl_neumann", std::cyl_neumann, {"nu", "x"});
    pair("ellint_1", std::ellint_1, {"k", "phi"});
    pair("ellint_2", std::ellint_2, {"k", "phi"});
    pair("comp_ellint_3", std::comp_ellint_3, {"k", "nu"});
    add(functions, "ellint_3", {"k", "nu", "phi"}, [](const Call& call) {
        return std::ellint_3(number(call, 0), number(call, 1), number(call, 2));
    });
}
#endif

} // namespace

void registerMath(Builtins& functions) {
    const auto single = [&](const char* name, double (*fn)(double)) {
        add(functions, name, {"x"}, [fn](const Call& call) { return fn(number(call, 0)); });
    };
    const auto pair = [&](const char* name, double (*fn)(double, double)) {
        add(functions, name, {"x", "y"}, [fn](const Call& call) {
            return fn(number(call, 0), number(call, 1));
        });
    };
    add(functions, "abs", {"x"}, [](const Call& call) -> Value {
        if (const auto* integer = std::get_if<Integer>(&call.arguments[0])) {
            return Integer(boost::multiprecision::abs(*integer));
        }
        return std::abs(number(call, 0));
    });
    single("fabs", std::fabs);
    single("sqrt", std::sqrt);
    single("cbrt", std::cbrt);
    pair("pow", std::pow);
    pair("hypot", std::hypot);
    single("ceil", std::ceil);
    single("floor", std::floor);
    single("round", std::round);
    single("trunc", std::trunc);
    pair("fmod", std::fmod);
    pair("remainder", std::remainder);
    pair("fdim", std::fdim);
    pair("fmin", std::fmin);
    pair("fmax", std::fmax);

    single("sin", std::sin);
    single("cos", std::cos);
    single("tan", std::tan);
    single("asin", std::asin);
    single("acos", std::acos);
    single("atan", std::atan);
    add(functions, "atan2", {"y", "x"}, [](const Call& call) {
        return std::atan2(number(call, 0), number(call, 1));
    });
    single("sinh", std::sinh);
    single("cosh", std::cosh);
    single("tanh", std::tanh);
    single("asinh", std::asinh);
    single("acosh", std::acosh);
    single("atanh", std::atanh);

    single("exp", std::exp);
    single("exp2", std::exp2);
    single("expm1", std::expm1);
    single("log", std::log);
    single("log10", std::log10);
    single("log2", std::log2);
    single("log1p", std::log1p);
    single("erf", std::erf);
    single("erfc", std::erfc);
    single("tgamma", std::tgamma);
    single("lgamma", std::lgamma);

    add(functions, "fma", {"x", "y", "z"}, [](const Call& call) {
        return std::fma(number(call, 0), number(call, 1), number(call, 2));
    });
    pair("copysign", std::copysign);
    pair("nextafter", std::nextafter);
    add(functions, "ldexp", {"x", "exp"}, [](const Call& call) {
        return std::ldexp(number(call, 0), integerArgument(call, 1));
    });
    add(functions, "scalbn", {"x", "exp"}, [](const Call& call) {
        return std::scalbn(number(call, 0), integerArgument(call, 1));
    });
    add(functions, "isfinite", {"x"}, [](const Call& call) {
        return std::holds_alternative<Integer>(call.arguments[0]) || std::isfinite(number(call, 0));
    });
    add(functions, "isnan", {"x"}, [](const Call& call) {
        return !std::holds_alternative<Integer>(call.arguments[0]) && std::isnan(number(call, 0));
    });
    add(functions, "isinf", {"x"}, [](const Call& call) {
        return !std::holds_alternative<Integer>(call.arguments[0]) && std::isinf(number(call, 0));
    });
    add(functions, "isnormal", {"x"}, [](const Call& call) {
        if (const auto* integer = std::get_if<Integer>(&call.arguments[0])) return *integer != 0;
        return std::isnormal(number(call, 0));
    });
    add(functions, "signbit", {"x"}, [](const Call& call) {
        if (const auto* integer = std::get_if<Integer>(&call.arguments[0])) return *integer < 0;
        return std::signbit(number(call, 0));
    });
    functions.emplace("nan", Builtin{[](const Call& call) -> Value {
        if (!call.arguments.empty() || !call.options.empty()) call.pos.fail("用法：nan()");
        return std::nan("");
    }});
#if defined(__cpp_lib_math_special_functions) && __cpp_lib_math_special_functions >= 201603L
    registerSpecialFunctions(functions);
#endif
}

} // namespace daoyu
