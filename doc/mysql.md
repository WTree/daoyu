# MySQL 插件

[语法帮助](README.md) · [模块与动态库](modules.md)

## 构建和运行

插件源码和构建配置位于 [src/plugin/mysql/](../src/plugin/mysql/)。在 macOS 或 Linux 上，先安装[项目构建依赖](../README.md)，另需 Boost.MySQL 和 OpenSSL 开发库。本机验证使用 Boost 1.84 和 OpenSSL 3。MySQL 插件默认关闭，在项目根目录执行以下命令启用。

```sh
cmake -S . -B build -DDAOYU_BUILD_MYSQL=ON
cmake --build build -j 4
./build/daoyu demo/mysql_pool.法
```

直接运行 [并发示例](../demo/mysql_pool.法)。插件生成在 `build/库/mysql.dylib` 或 `build/库/mysql.so`。部署时可把插件放在入口脚本旁边、入口脚本目录的 `库/` 或解释器旁边的 `库/` 里。用 `import mysql` 加载。

## 连接配置

在启动命令的工作目录创建 `.env.mysql`。从项目根目录运行示例时，文件就放在项目根目录。首次创建时可以用以下命令，已有文件时直接编辑。

```sh
touch .env.mysql
chmod 600 .env.mysql
git check-ignore -v .env.mysql
git ls-files -- .env.mysql
```

第一条 Git 命令应显示 `.gitignore` 中的忽略规则，第二条应没有输出。每位使用者在本机填写自己的配置，示例脚本只引用文件路径。以下是占位示例。

```text
HOST=db.example.org
PORT=3306
USER=reader
PASSWORD=填写实际密码
DATABASE=shop
CA=/path/to/ca.pem
```

每行一个键值对，值从第一个 `=` 后开始，无需引号。默认端口为 3306。省略 `CA` 时使用 OpenSSL 默认信任库。插件要求 TLS，校验证书链和服务器主机名。连接配置使用文件路径，支持相对路径和绝对路径。

| 字段 | 填写内容 |
| --- | --- |
| `HOST` | 数据库服务器的主机名，需与证书匹配 |
| `PORT` | 数据库端口，默认 3306 |
| `USER`、`PASSWORD` | 登录账号和密码，密码可为空 |
| `DATABASE` | 默认数据库名 |
| `CA` | 可选，信任的 CA 证书文件路径 |

如果 `git ls-files` 显示了该文件，先用 `git rm --cached -- .env.mysql` 取消跟踪，保留本地配置。忽略规则只对未跟踪的文件生效。

## 执行 SQL

```text
import mysql
令 池 = mysql.连接(配置 = ".env.mysql", 丝 = 2)
令 行 = mysql.执行(连接 = 池, 语句 = "SELECT ? AS 名字, ? AS 数量", 参数 = ["茶", 3])
输出 行[0]["名字"], 行[0]["数量"]
令 mysql.关闭(池)
```

输出 `茶 3`。用 `?` 绑定参数，按顺序传入数组。没有占位符时可省略参数。每次执行一条 SQL。

- `mysql.执行` 有结果集时返回对象数组，空结果返回 `[]`。没有结果集时返回影响行数。
- `mysql.查询` 使用相同参数，始终返回对象数组。列名重复时用 SQL 的 `AS` 区分。
- SQL `NULL` 对应 `无`，整数和浮点数保留数字类型。日期、时间和十进制定点数返回字符串，二进制列返回原始字节字符串。
- 用 `渡/劫` 处理连接、SQL 或参数错误。网络错误后连接会被丢弃，语句不会自动重试。

没有参数和 `?` 的 SQL 直接执行。带参 SQL 在每条物理连接上缓存最近使用的 32 条预处理语句，按原始 SQL 文本匹配。重复执行时只发送新的参数，结果每次都从服务器读取。超出上限时关闭最久未使用的语句。

## 连接池与并发

`mysql.连接()` 默认读取 `.env.mysql`，连接上限为 4。指定 `丝` 时范围为 1 到 64。默认先建立一条连接，按并发需求增加。可用 `预热` 指定启动时并行建立的连接数，取值为 1 到 `丝`。每个任务独占一条连接，成功后归还。等待空闲连接及单次网络操作的超时分别为 10 秒。

示例里 `线程池(丝 = 4)` 提供 4 个工作线程，`mysql.连接(配置 = ".env.mysql", 丝 = 2, 预热 = 2)` 并行建立 2 条数据库连接。先用 `衍(工人) mysql.执行(...)` 提交任务，再用 `待` 取回结果。关闭池后拒绝新的查询，已在执行的查询结束后释放连接。

同一连接池的连续调用可能使用不同连接。第一版适合独立 SQL，跨语句事务需要固定连接。
