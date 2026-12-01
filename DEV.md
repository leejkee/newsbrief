# 多主题 RSS 简报服务 · 开发指南（V1）

以同目录 PRD.md 为行为依据。面向一台 Debian VPS，服务、定时任务及管理 CLI 均使用 C++20 编写。以下第三方库为首版建议。先用离线 RSS 样本和假模型跑通发布流程，验收不依赖云模型、真实邮箱或公网订阅源。

## 1. 单机部署与配置

### 构建与依赖

使用 CMake + Ninja。建立共享业务逻辑的静态库、命令行程序 newsbrief 和离线测试目标。将编译特性设为 cxx_std_20，关闭编译器扩展。以 Debian 12 / GCC 12 为部署基线；Windows 开发者可在 WSL 的 Debian 环境中复用同一套构建流程。

| 模块 | 建议实现 |
|---|---|
| 取稿 API | cpp-httplib 注册 GET 路由，服务监听回环地址。只读连接执行查询，结果序列化后返回。 |
| 出站请求 | libcurl 负责 RSS GET、模型 HTTPS POST 和 SMTP 通知。设置连接与总超时，校验证书；下载回调累计字节并执行上限。 |
| JSON | nlohmann/json 编解码模型请求、供应商响应和取稿结果。先检查 HTTP 状态与必需字段，再从响应中提取 diff 文本。 |
| Feed 和配置 | pugixml 解析 RSS 2.0 的 item 和 Atom 的 entry，分别处理原文链接、条目标识、缺失日期；以真实格式的本地样本验收。toml++ 读取下方配置。 |
| 持久化与 ID | SQLite C API，使用预编译语句和绑定参数；用 RAII 管理连接、语句和写事务。OpenSSL RAND_bytes 生成随机输入，EVP 计算 SHA-256。 |

Debian 开发环境建议安装：

```sh
sudo apt install build-essential cmake ninja-build pkg-config libcpp-httplib-dev libcurl4-openssl-dev nlohmann-json3-dev libpugixml-dev libtomlplusplus-dev libsqlite3-dev libssl-dev
```

优先链接系统包。cpp-httplib 使用发行版提供的 pkg-config 信息，确保头文件、编译选项与链接库一致。构建及测试入口约定如下，测试通过 CTest 注册。

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

### 进程及运行方式

同一个 newsbrief 可执行文件提供 serve、tick、cleanup 和 topic 子命令。serve 只提供读取接口，tick 处理到期主题和清理提醒，cleanup 独立执行午夜删除。测试中通过函数参数注入时钟、Feed 下载、模型请求及邮件发送，离线执行完整业务流程。

一个仓库、同一份 SQLite。HTTP 进程只读，绑定 127.0.0.1；默认由 systemd timer 每天北京时间 09:00 调用一次 tick。主题显式启用或解除挂起时单独检查。另由午夜任务触发清理。把采集、清理、管理员恢复实现为独立可调用操作，使慢模型请求不阻塞 HTTP 或午夜删除。配置业务时区；开机扫描错过的清理边界，立即删除已过期成稿。离线期间无法保证准时执行，记录实际执行时间。

建议提供本机 CLI：topic add 创建配置并分配 ID，topic status 查看运行状态和失败原因，topic enable/disable 开关主题，topic resume 解除流程挂起。管理员通过 SSH/Workbench 使用。resume 默认重新拉取仍可见的 Feed，执行至多一次补收；原始草稿已释放，重新运行时来源可能变化。管理员显式恢复前禁止自动重试模型请求。

主题示例（TOML 示意，topic_id 由创建命令生成）：

```toml
name = "嵌入式控制周报"
enabled = true
schedule = "0 9 * * 1"
window_days = 7
editor_instruction = "关注 TI、ST 的电机控制与电源更新。每条写清更新内容，保留来源链接。"
token_budget = 16000
max_output_tokens = 3000
retention_days = 14
notify_before_cleanup = true
feeds = ["https://example.org/news/rss.xml"]
```

示例 URL 和预算仅作占位。日报使用日计划及 1 天窗口；验证计划、窗口、预算和时区。订阅地址只能来自管理员配置。LLM、SMTP 凭据由服务器环境提供。主题配置保存生成的 ID；重载配置按该 ID 匹配，拒绝重复 ID。主题名、配置文件名和内容变化均不触发新 ID。

## 2. 数据与提交边界

| 表 | 关键字段和约束 |
|---|---|
| topics | topic_id 主键（SHA-256 哈希随机字节，冲突重生），last_issue_no，last_collection_at，blocked_reason；手动启用状态来自配置 |
| runs | topic_id、计划时刻/补收窗口、状态、阶段、错误类别、用量；同主题同计划槽唯一。记录执行结果，不记录候选正文或模型往返文本 |
| issues | 主键 (topic_id, issue_no)，run_id 唯一，generated_at、generated_on、body_md。列表按期号降序 |
| seen_items | topic_id、源标识、条目标识哈希、首次处理时间。优先源内 GUID，回退原文链接；同源供多个主题时各自判断 |
| cleanup_notices | 主题、目标清理日期和提醒状态，防止同一天每次 tick 都发信 |

每个主题只允许一个任务实际执行，可用 VPS 本机文件锁配合运行记录；网络调用在事务外执行。发布时开启短写事务，复核主题状态，在同一事务内写成稿、推进期号、登记本批已处理条目、结束运行。空期只登记已处理条目和完成状态。发布失败则回滚，另行持久化挂起原因。崩溃恢复时检查未完成 run；如果可能已发出模型请求且无法确认结果，挂起待处理。SQLite 配置合理的忙等待和 WAL；读取方只会看到已提交的整期。

成功处理但被筛掉的条目也记入去重。对无发布日期的条目用首次观察时间；标识至少覆盖该条目仍出现在 Feed 的时间，以免旧条目反复入选。只有失败来源的期刊可以推进期号，但不会把失败抓取算作成功采集。部分来源成功且本轮已提交时记下成功采集时间。补收与紧邻的正常计划共享去重记录，原计划时刻保持不变。

## 3. 从 Feed 到成稿

1. 独立抓取配置中的 Feed 并解析，设置超时和响应体大小上限。失败转换成来源名及可公开的简短原因。按主题窗口、条目标识和同批原文链接去重。保留原始链接映射，候选用短编号引用。
2. 生成确定性的 Markdown 草稿。每条使用稳定的本期引用，例如 `[S01]`，映射到真实原文链接。来源材料作为文本数据；禁止模型调用工具或执行返回的命令。
3. 每次任务默认最多发送一次文本模型请求，libcurl 请求适配器不自动重试。将指令、候选材料、消息包装计入输入，预留输出（包括供应商计费的推理 token）。在供应商支持的上限内设置输出限制。无法可靠估算时使用保守上界或中止；单纯用字符数除以常数无法保证预算。记录已知用量，超时后的未知用量单独标记。
4. 指定 unified diff 目标为内存中的 draft.md；上下文和行号必须精确匹配。约定空 diff 表示原样保留；删光所有候选表示全部落选。截断输出、无效差异、未知来源引用均触发挂起。禁止新增文件、任意路径和模糊匹配；直接在内存应用，避免调用系统 patch 或 shell。成稿中的原文链接由程序按保留引用回填，合并项可引用多个来源。缺少链接的候选建议跳过并记录来源数据问题。
5. 按 PRD 的结果表决定发布、跳过或挂起。由程序追加采集异常说明。记录成稿的实际生成日期；任务结束后释放全部中间正文，确保应用日志和libcurl 调试日志也遵循同一规则。

## 4. 只读 HTTP 契约

| GET 路径 | 成功结果 |
|---|---|
| /v1/topics | 主题 ID 和显示名称列表，供调用方发现主题 |
| /v1/topics/{id}/issues | JSON，按期号降序返回当前保留的期号和生成日期；无稿时返回空列表 |
| /v1/topics/{id}/issues/latest | JSON，含 topic_id、issue_no、generated_on、body_md |
| /v1/topics/{id}/issues/{number} | 同上，指定期号；number 为正整数 |

latest 路由先于动态期号路由匹配。未知主题返回 404 topic_not_found；已知主题无最新稿返回 404 no_issue；指定稿件不存在或已清理返回 404 issue_not_found。挂起主题仍返回保留期内的最新稿及原生成日期。接口不触发采集或写入阅读记录。

## 5. 清理时钟

按业务本地日期计算 notice_day = generated_on + retention_days，删除边界为 notice_day 次日 00:00。建议在通知日 09:00 汇总每个开启提醒主题的待删期号；服务当日晚些时候才上线则当天补发。邮件只列主题、期号、日期和删除时间。删除任务按到期条件独立扫描，不依赖邮件状态。主题停用或挂起也照常清理；保留主题的最后期号和必要状态。

## 6. 分步交付与验收

| 阶段 | 可演示结果 | 必过场景 |
|---|---|---|
| 1 · 数据与读取 | CLI 建主题，写入测试成稿，HTTP 可查询 | 两个同名主题均从 1 开始；改名后 ID 稳定；清空成稿后期号延续 |
| 2 · 离线采集与编辑 | 固定 Feed 加假模型 diff 生成一期 Markdown | 标题条目无虚构摘要；重复条目只处理一次；同一 Feed 可供两个主题独立筛选；没有抓取原文网页 |
| 3 · 真实模型与异常 | 可替换的文本模型适配器；本机可检查并解除挂起 | 空期跳过；部分/全部源失败写入成稿；预算不足时零调用；错误 diff 或超时挂起；重启仍挂起且 latest 不变 |
| 4 · 调度、清理与部署 | 安装 HTTP 服务和两个定时任务，用模拟时钟验收周期 | 暂停三周期只补最近一期；周期内已取过则等待；并发 tick 不重复出刊；午夜删稿、邮件失败照删、重启补清；历史全删后 latest 返回约定错误 |

验收使用临时数据库、可注入时钟、假 HTTP/LLM/SMTP 客户端。加入完整样例：上期为 7 → 流程异常仍读到 7 → 管理员恢复后成功发布 8 → 8 到期删除后编号进度仍为 8。最后在 VPS 上以一个主题做一次真实出刊及 HTTP 取稿验证。
