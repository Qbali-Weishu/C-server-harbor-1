# kvcached

接入网关体系的**会话缓存微服务**。原为网关主干仓库 access 层的内嵌缓存模块,
自 1.3 起抽离为独立进程独立部署,为同节点的网关 worker 提供会话票据与限流计数的
近端缓存,替代跨机房访问中心缓存集群的慢路径。

- 单线程 epoll 事件驱动,纯 C 实现,无第三方依赖
- TCP 文本协议(见 `docs/protocol.md`),worker 侧以长连接接入
- 键级 TTL(惰性过期 + 后台周期扫描)
- 全局内存记账上限 + LRU 淘汰
- 周期性 STATS 统计日志,节点侧采集器按分钟抓取 `STATS` 汇总为监控指标

## 构建

```
make
```

产物为 `build/kvcached`。要求 gcc/make,Linux(依赖 epoll)。

## 运行

```
build/kvcached -c config/kvcached.conf
```

- `-p <port>` 可覆盖配置中的监听端口
- `-V` 打印版本
- 日志输出到 stdout,由进程守护统一重定向落盘

## 目录

```
src/       服务源码(模块划分见 docs/architecture.md)
config/    节点部署配置
docs/      协议与架构文档
scripts/   运维排查用命令行客户端
```

## 快速验证

```
build/kvcached -c config/kvcached.conf &
python3 scripts/kvc-cli.py set sess:demo 60 hello
python3 scripts/kvc-cli.py get sess:demo
python3 scripts/kvc-cli.py stats
```
