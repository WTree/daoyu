# 解释器开发与扩展

[语法帮助](README.md) · [项目首页](../README.md)

## 工程结构

公开头文件在 `include/daoyu/`。CMake 目标会传递所需的头文件路径和链接依赖。测试在 `tests/`，用 CTest 运行。

| 目录 | CMake 目标 | 职责与依赖 |
| --- | --- | --- |
| `src/syntax/` | `daoyu::syntax` | 分词、语法树和位置诊断，只依赖 C++17 标准库。 |
| `src/runtime/` | `daoyu::runtime` | 作用域、函数调用、数值和运算，依赖语法库和 Boost。 |
| `src/stdlib/` | `daoyu::stdlib` | 注册内置函数，处理 `取` 的文件和网络访问，依赖运行时和 libcurl。 |
| `src/cli/` | `daoyu` | 读取源文件，执行程序或打印语法树，链接标准库。 |

只构建解析器时使用 `-DDAOYU_SYNTAX_ONLY=ON`。需要执行程序但自行提供内置函数时使用 `-DDAOYU_BUILD_STDLIB=OFF`，此时构建解析器和运行时。两种模式分别用独立的构建目录。

```sh
cmake -S . -B build-syntax -DDAOYU_SYNTAX_ONLY=ON
cmake --build build-syntax
cmake -S . -B build-runtime -DDAOYU_BUILD_STDLIB=OFF
cmake --build build-runtime
```

## 扩展内置函数

链接 `daoyu::stdlib` 并包含 `<daoyu/interpreter.hpp>` 后，可以用 `daoyu::execute(program, output)` 运行默认标准库，或给这次执行增加一个函数。

```cpp
#include <daoyu/interpreter.hpp>
#include <iostream>

int main() {
    auto functions = daoyu::standardBuiltins();
    functions.emplace("回声", daoyu::Builtin{[](const daoyu::Call& call) -> daoyu::Value {
        if (call.arguments.size() != 1 || !call.options.empty()) {
            call.pos.fail("回声需要一个位置参数");
        }
        return call.arguments.front();
    }, {"值"}});
    daoyu::execute(daoyu::parse("显 回声(值 = 42)"), std::cout, functions);
}
```

要让 CLI 默认提供新函数，在 `src/stdlib/builtins.cpp` 的 `standardBuiltins()` 注册它。运行时按源码顺序求值，函数从 `Call.arguments` 读取位置参数，从 `Call.options` 读取键值选项。函数负责检查参数数量、类型和选项名。仅链接 `daoyu::runtime` 时，包含 `<daoyu/runtime.hpp>` 并直接传入自己的 `daoyu::Builtins`。完整的扩展测试见 `tests/runtime.cpp`。

## 查看语法树

```sh
./build/daoyu --ast 最大公约数.法
```

每行开头是源码行号和列号，从 1 开始按 Unicode 码点计数。缩进表示父子关系。语法错误和运行错误会显示文件名、行列号、原因及源码行，用 `^` 标出位置，并返回状态码 1。跨文件调用出错时也会显示模块内的位置。

例如，`令 主()` 解析成一条令语句，其子节点是调用表达式。

```text
  18:1 令
    18:3 调用 主
```

选项显示为 `选项` 加源码中的名字。例如 `header: {a -> 2}` 显示为 `选项 header`，下方是 `字段 a` 和 `数字 2`。`方法: "POST"` 的选项下方直接显示字符串。

C++ 注册函数时用 `daoyu::Builtin{回调, {"参数名"}}` 提供名称。动态库可额外导出 `daoyu_parameters_v1`，按声明顺序返回参数名。未提供名称的扩展函数使用 `参数1`、`参数2` 等序号。
