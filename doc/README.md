# 道语语法帮助

[项目首页与构建步骤](../README.md) · [内置函数速查](builtins.md) · [完整语法规则](grammar.md) · [解释器开发与扩展](development.md)

## 常用写法

| 用途 | 示例 | 说明 |
| --- | --- | --- |
| 变量与赋值 | `令 数 = 1` | [查看示例](basics.md) |
| 定义函数 | `敕 加(甲, 乙):` | [查看示例](functions.md) |
| 调用并接收结果 | `令 和 = 加(甲 = 2, 乙 = 3)` | [查看示例](functions.md#命名参数) |
| 输入 | `令 名字 = 输入("姓名：")` | [查看示例](functions.md#交互输入) |
| 输出 | `输出 "你好", 名字` | [查看示例](functions.md#输出) |
| 命令行参数 | `令 数 = 参(1, 10)` | [查看示例](functions.md#递归与命令行参数) |
| 数组 | `数组 分数 = [80, 90]` | [查看示例](data.md#数组) |
| 数学函数 | `输出 abs(-3), sqrt(9), pow(2, 10)` | [函数与参数](math.md) |
| 正则 | `律("编号42", "[0-9]+", 查 = "首")` | [查看示例](data.md#正则匹配) |
| JSON | `json('{"分数":90}')["分数"]` | [查看示例](data.md#json) |
| 引用 | `令 地址 = &分数` | [查看示例](data.md#变量地址和引用) |
| 条件与循环 | `判 数 > 0:` | [查看示例](basics.md#条件与循环) |
| 错误处理 | `渡:` 与 `劫 错误:`，或 `try:` 与 `catch error:` | [查看示例](basics.md#处理运行错误) |
| 引入模块 | `从 算术 请 加` | [查看示例](modules.md) |
| MySQL | `import mysql`，再用 `mysql.执行(池, "SELECT 1 AS ok")` | [连接与查询](mysql.md) |
| 文件与网络请求 | `令 内容 = 取(地址 = "demo/input.法")` | [查看示例](io.md) |
| HTTP 服务 | `令 监听(地址 = "127.0.0.1", 端口 = 8000, 处理 = 首页)` | [查看示例](http-server.md) |
| 异步与等待 | `令 任务 = 衍 眠(100)` | [查看示例](async.md) |
| 线程池 | `令 池 = 线程池(丝 = 2)` | [查看示例](async.md#线程池) |
| 时间格式化 | `输出 今("yyyy-MM-dd")` | [查看示例](async.md#当前时间) |

## 运行示例

在项目根目录运行下列命令。点击示例名查看源码。

| 示例 | 命令 |
| --- | --- |
| [交互输入](../demo/input.法) | `./build/daoyu demo/input.法` |
| [数学函数](../demo/math.法) | `./build/daoyu demo/math.法` |
| [正则与 JSON](../demo/regex_json.法) | `./build/daoyu demo/regex_json.法` |
| [递归阶乘](../demo/jiechen.法) | `./build/daoyu demo/jiechen.法 5` |
| [成绩统计](../demo/成绩.法) | `./build/daoyu demo/成绩.法 报告.txt` |
| [模块与命令](../demo/模块.法) | `./build/daoyu demo/模块.法` |
| [异步函数与等待](../demo/异步.法) | `./build/daoyu demo/异步.法` |
| [线程池与并发休眠](../demo/线程池.法) | `./build/daoyu demo/线程池.法` |
| [时间格式化与计时](../demo/时间.法) | `./build/daoyu demo/时间.法` |
| [GitHub API 请求](../demo/github_rate_limit.法) | `./build/daoyu demo/github_rate_limit.法` |
| [自定义 HTTP 页面](../demo/http_server.法) | `./build/daoyu demo/http_server.法 8000` |
| [FastAPI 风格的 JSON 接口](../demo/http_api.法) | `./build/daoyu demo/http_api.法 8000` |
