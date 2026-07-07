# kvcached 架构说明

## 定位

kvcached 是接入网关体系中的节点级会话缓存微服务。网关 worker 处理请求时需要
高频读取会话票据(`sess:*`)与限流计数(`rl:*`),这两类数据原先直连中心缓存
集群,跨机房 RTT 在高峰期放大了接入延迟。1.3 版本起将 access 层内嵌缓存模块
抽离为本进程,与 worker 同节点部署,worker 以本机长连接接入。

上游写路径(登录、续期、计数刷新)由网关 worker 直接写入本服务,并由各 worker
自行决定 TTL;本服务不做持久化,节点重启即冷启动。

## 模块划分

```
main.c      进程入口:参数、配置、信号
config.c    key=value 配置文件解析
log.c       统一日志(等级过滤,行格式固定,供节点日志采集)
server.c    epoll 事件循环、监听/接入、定时任务驱动
conn.c      连接对象与进出缓冲(动态缓冲、压缩)
proto.c     命令行切分
cmd.c       命令实现与应答编码
db.c        存储门面:哈希表 + LRU + 内存记账的组合与淘汰
dict.c      链式哈希表(FNV-1a,2 的幂桶数,超载翻倍)
lru.c       全局双向链表(头=最近使用,尾=淘汰候选)
expire.c    过期:命令路径惰性删除 + 后台周期增量扫描
entry.c     条目生命周期与 footprint 计量
memacct.c   字节级内存记账与限额判定
util.c      时钟等杂项
```

## 数据结构与所有权

每个缓存条目(`kv_entry`)同时挂接在两个结构上:

- `dict`:按 key 寻址的哈希链
- `lru`:全局递近链表,决定淘汰顺序

条目的内存计量(`entry_footprint` = 固定开销 + klen + vlen)记入 `mem_acct`,
淘汰判定只看记账值与 `mem_limit_bytes` 的比较,不读取系统内存指标。

## 删除路径

条目可能经由四条路径离开缓存:

1. `DEL` 命令
2. LRU 淘汰(写入前超限触发 `db_evict_if_needed`;覆写前增量预留触发
   `db_make_room`)
3. 后台周期扫描过期(`expire_cycle`,每轮扫描有限个桶,增量推进)
4. 命令路径惰性过期(`expire_lazy_check`)

四条路径分别计入 STATS 的 `dels` / `evictions` / `expired_cycle` /
`expired_lazy`,监控侧以此区分容量压力(evictions 增长)与 TTL 行为。

路径 1~3 完成立即回收;路径 4 自 1.4 起采用延迟回收以减少热路径上的
分配器延迟毛刺。

## 覆写与增量预留

`SET` 覆写已有键采用原地换值:换值期间新旧缓冲短暂并存,换值前按增量
做容量预留(`db_make_room`),记账按换值前后差额调整。

## 定时任务

事件循环以 50ms 为节拍轮询定时器:

- 每 `expire_cycle_ms` 执行一轮过期扫描,扫 `expire_cycle_buckets` 个桶
- 每 `stats_log_ms` 输出一行 stats 日志,节点采集器按分钟抓取 STATS 生成
  监控指标(字段与 STATS 一致)

## 容量模型

节点内存预算固定,`mem_limit_bytes` 由部署系统按机型下发。设计假设:
worker 侧流量以读为主,写入速率有限,LRU 淘汰只在容量真正吃紧时发生;
`evictions` 长期为 0 是健康状态的预期形态。
