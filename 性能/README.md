# 道语与 FastAPI 的 HTTP 性能对照

道语运行 [商品查询示例](../demo/http_api.法)，Python 运行 [FastAPI 对照服务](fastapi_app.py)。两个服务都从内存读取同一组商品数据。测试在本机回环地址上进行，只使用系统分配的临时端口。

## 运行

在 macOS 或 Linux 上，先按[项目首页](../README.md)安装构建依赖。压测另需 Node.js 22 或更新版本、Python 3.11 和 pip。在仓库根目录执行以下命令。

```sh
cmake -S . -B build-perf -DCMAKE_BUILD_TYPE=Release
cmake --build build-perf --target daoyu -j 4
python3 -m venv 性能/.venv
性能/.venv/bin/python -m pip install -r 性能/requirements.txt
node 性能/http.cjs
```

脚本自动启动并停止两个服务。先核对 6 个请求的状态码、内容类型和 JSON 正文，包含正常响应、编号错误和商品不存在。随后对 `/items/2` 和 `/health` 分别测试 1 和 32 个并发连接。任一响应不一致时，脚本会退出并返回非零状态。

## 测量方式

- 每个服务使用一个进程。FastAPI 由 Uvicorn 启动，使用一个工作进程、uvloop 和 httptools，关闭访问日志。
- 每条 HTTP/1.1 长连接同时只发送一个请求，收到完整响应后才发送下一个。连接建立耗时不计入结果。
- 每组先预热 0.5 秒，再交替测试两边各 5 轮，每轮至少 1.2 秒。输出每轮请求数/秒，以及各轮吞吐量、P50、P99 的中位数。延迟从发送请求计到收到完整正文，单位为毫秒。

## 本机实测记录

以下为提交 `3801c2f` 上的原始对照结果。环境为 macOS 26.7.3、Intel Core i7-1068NG7、Node.js 24.10.0、CPython 3.11.5。Python 依赖版本见 [requirements.txt](requirements.txt)。

| 接口 | 并发连接 | 道语请求/秒 | FastAPI 请求/秒 | 道语 P99 | FastAPI P99 |
| --- | ---: | ---: | ---: | ---: | ---: |
| `/items/2` | 1 | 7,325 | 2,896 | 0.272 ms | 0.801 ms |
| `/items/2` | 32 | 21,913 | 5,804 | 2.749 ms | 10.611 ms |
| `/health` | 1 | 11,519 | 6,380 | 0.162 ms | 0.240 ms |
| `/health` | 32 | 23,856 | 6,228 | 2.880 ms | 10.369 ms |

## 仓库脚本复测

同一台机器上按上述步骤重新安装测试依赖，运行 `node 性能/http.cjs`，6 个接口检查和全部压测轮次通过。

| 接口 | 并发连接 | 道语请求/秒 | FastAPI 请求/秒 | 道语 P99 | FastAPI P99 |
| --- | ---: | ---: | ---: | ---: | ---: |
| `/items/2` | 1 | 7,599 | 5,017 | 0.270 ms | 0.414 ms |
| `/items/2` | 32 | 39,393 | 7,305 | 1.775 ms | 8.456 ms |
| `/health` | 1 | 11,644 | 6,329 | 0.149 ms | 0.249 ms |
| `/health` | 32 | 42,759 | 9,276 | 1.580 ms | 6.631 ms |

两次测试的吞吐量有明显波动。例如，32 连接商品查询在复测中，道语 5 轮为 19,268～41,889 请求/秒。压测客户端与服务在同一台机器上共享 CPU，结果仅代表这两个内存接口。
