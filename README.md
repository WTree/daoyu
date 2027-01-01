# 道语

道语源文件用 UTF-8 编码，推荐扩展名为 `.法`。解析器按文件内容读取，也支持原来的 `.道` 文件。

[语法帮助与示例](doc/README.md) · [内置函数速查](doc/builtins.md) · [解释器开发与扩展](doc/development.md)

## 构建和运行

在项目目录用 CMake 3.16+ 和 C++17 编译器构建。构建需要 Boost.Multiprecision 头文件和 libcurl 开发库，分别用于任意精度整数和 `取` 的地址读取。

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
./build/daoyu 最大公约数.法
```

[最大公约数.法](最大公约数.法) 输出两行。

```text
最大公约数 6
有公因数
```

## 第一个脚本

把下面的代码保存为 `问候.法`。运行 `./build/daoyu 问候.法`，输入“小明”后按回车，屏幕会显示“你好，小明”。

```text
敕 问候(名字):
    归 "你好，" + 名字

令 姓名 = 输入("姓名：")
输出 问候(姓名)
```

更多例子见 [函数与参数](doc/functions.md)、[文件与网络请求](doc/io.md) 和 [异步与线程池](doc/async.md)。
