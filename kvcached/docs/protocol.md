# kvcached 文本协议(v1)

TCP 长连接,请求为一行命令,行尾 `\r\n`。SET 命令的 value 以定长体紧随命令行,
避免对 value 内容做转义,value 可含任意字节。

## 命令

### SET

```
SET <key> <ttl_sec> <vlen>\r\n
<value 原始字节,共 vlen 字节>\r\n
```

- `ttl_sec` 为 0 表示不过期;上限 2592000(30 天)
- `vlen` 上限由 `max_value_bytes` 配置
- 键已存在则覆写 value,并按本次参数重置 TTL、刷新 LRU 位置
- 应答:`+OK\r\n`

### GET

```
GET <key>\r\n
```

- 命中:`$<vlen>\r\n<value>\r\n`,并刷新 LRU 位置
- 未命中(含已过期):`$-1\r\n`

### DEL

```
DEL <key>\r\n
```

- 应答 `:1\r\n`(删除成功)或 `:0\r\n`(键不存在或已过期)

### EXPIRE

```
EXPIRE <key> <ttl_sec>\r\n
```

- 对已存在的键重设 TTL;`ttl_sec` 为 0 表示移除 TTL
- 应答 `:1\r\n` 或 `:0\r\n`(键不存在)

### TTL

```
TTL <key>\r\n
```

- 应答 `:<剩余秒数>\r\n`(向上取整);无 TTL 为 `:-1\r\n`;键不存在为 `:-2\r\n`

### STATS

```
STATS\r\n
```

逐行返回 `名称 值`,以 `END\r\n` 结束。字段:

| 字段 | 含义 |
|---|---|
| version | 服务版本 |
| items | 当前条目数 |
| used_memory | 记账内存用量(字节),即时反映逻辑删除后的存活条目占用 |
| mem_limit | 记账上限(字节) |
| evictions | 累计 LRU 淘汰条数 |
| expired_lazy | 累计惰性过期删除条数(命令路径触发) |
| expired_cycle | 累计后台扫描过期删除条数 |
| hits / misses | GET 命中/未命中 |
| sets / dels | 累计 SET / DEL 成功次数 |
| conns_current | 当前连接数 |
| uptime_ms | 进程运行时长 |

### PING / QUIT

- `PING\r\n` → `+PONG\r\n`
- `QUIT\r\n` → `+OK\r\n` 后服务端关闭连接

## 错误

统一为 `-ERR <说明>\r\n`。

- 协议帧错误(如 value 体尾部缺 `\r\n`、行超长)在应答后关闭连接
- `SET` 命令行校验失败但 `vlen` 合法时,服务端应答错误后仍会按 `vlen`
  吞掉随后的 value 体,保持连接与帧同步;`vlen` 本身非法时无法再信任
  帧边界,应答后关闭连接

## 语义约定

- 过期判定以服务端时钟为准,精度毫秒;已过期但尚未被删除的键,任何命令路径
  都视其为不存在
- 内存上限生效方式:写入前若记账用量超限,从 LRU 尾部逐条淘汰直至回到限内;
  允许单次写入后的瞬时超限,在下一次写入前回收
