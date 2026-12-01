# 多主题 RSS 简报服务

支持按计划读取在线 Feed，也支持手动读取在线或本地 Feed，使用 DeepSeek 或通义千问编辑 Markdown 成稿，再通过 HTTP 取稿。也可使用本地 diff 离线出刊。

## 模块布局

每个可复用模块在 `src/<模块名>/CMakeLists.txt` 中定义自己的库 target。`.cpp` 与该文件同级，对外头文件放在 `include/<模块名>/`，内部头文件放在 `private/`。调用方通过 `target_link_libraries` 声明用到的模块。

| Target | 对外头文件 | 职责 |
| --- | --- | --- |
| `newsbrief::store` | `<newsbrief_store/newsbrief_store.hpp>` | 主题配置、成稿读写与清理 |
| `newsbrief::api` | `<newsbrief_api/newsbrief_api.hpp>` | 注册只读 HTTP 路由 |
| `newsbrief::model` | `<newsbrief_model/newsbrief_model.hpp>` | 模型认证、请求前预算检查和响应解析 |
| `newsbrief::collection` | `<newsbrief_collection/newsbrief_collection.hpp>` | 离线 Feed 解析、草稿编辑和出刊 |

`src/cli/` 组合各模块生成 `newsbrief`，`tests/` 通过相同的公开接口运行离线验收。

## 构建和验收

在 Debian 开发环境安装依赖并构建。

```sh
sudo apt install build-essential cmake ninja-build pkg-config libcpp-httplib-dev libpugixml-dev libcurl4-openssl-dev libsqlite3-dev libssl-dev nlohmann-json3-dev libtomlplusplus-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

测试使用独立临时库和回环地址的临时端口。样稿只存在于测试库中。

## 创建主题并启动取稿接口

从项目目录直接运行 `build/newsbrief` 时，默认使用调试模式。`serve` 和 `tick` 检查当前工作目录，缺少 `topic.local.toml` 时复制同目录的 `topic.example.toml`，或使用构建时内置的模板。也可先用 `topic init` 单独生成配置。

模板预设 Steam 游戏折扣日报。可直接用 `topic add` 导入 SQLite，也可先按需修改订阅地址和编辑指令。模板默认暂停，配置好模型凭据后可用 `build/newsbrief topic enable "$id"` 启用采集。首次启动 `serve` 前需要先导入主题。

```sh
export NEWSBRIEF_DB="$PWD/newsbrief.sqlite3"
mkdir -p topics
build/newsbrief topic init
# 可以先按需编辑 topic.local.toml。
id=$(build/newsbrief topic add topic.local.toml)
build/newsbrief topic export "$id" > "topics/$id.toml"
build/newsbrief topic status
build/newsbrief serve 8080
```

在另一终端运行 `curl http://127.0.0.1:8080/v1/topics` 查看主题。访问 `/v1/topics/{id}/issues` 可列出期号，追加 `/latest` 或 `/{正整数期号}` 可获取单期。新建主题的列表为空。

编辑导出的 TOML 后，运行 `build/newsbrief topic reload topics` 更新配置。按文件中的 topic_id 匹配，目录中各配置在同一事务提交。当前计划字段支持固定时分的每日和每周计划，例如 `0 9 * * *` 或 `0 9 * * 1`。手动运行 `build/newsbrief cleanup` 会按上海日期删除已过清理边界的成稿。

## 管理 RSS 和 Atom 订阅源

创建主题时，在 TOML 的 `feeds` 数组中填入至少一个订阅地址。可运行 `topic init` 生成 `topic.local.toml` 后替换占位地址，再用 `topic add` 导入。已有主题可以直接在 CLI 中编辑订阅源。以下命令中的 URL 应换成实际 RSS 或 Atom 地址。

```sh
id=替换为实际主题ID
url='https://example.org/feed.xml'
build/newsbrief feed check "$url"
build/newsbrief feed list "$id"
build/newsbrief feed add "$id" "$url"
build/newsbrief collect "$id" deepseek
```

`feed check` 下载并解析一次 Feed，输出可用条目数。它不调用模型，也不写入数据库。填可直接访问的订阅地址。如果返回 `feed HTTP 301` 等跳转状态，使用跳转后的最终地址。`feed list` 按采集顺序输出 JSON 数组。`feed add` 将地址追加到主题，`feed remove "$id" "$url"` 按完整地址移除。同一个完整 URL 重复添加或移除时输出 `unchanged`。每个主题至少保留一个源。

订阅源编辑保存到 `NEWSBRIEF_DB` 指向的数据库，下一轮采集读取更新后的清单。新增条目既可通过 `collect` 立即采集，也可等 `tick` 到期后处理。如果还用导出的 TOML 管理主题，编辑后重新 `topic export` 更新副本，避免日后 `topic reload` 导入旧清单。移除来源不会删除已发布的成稿。

### 想法：从公开仓库同步订阅源

将可共享的 RSS / Atom 订阅源清单放在独立的公开 Git 仓库中，统一维护和审查更新。为主题配置清单地址后，`newsbrief` 可从该仓库拉取订阅源清单，并在后续采集中使用。这项功能待实现。

### 从 Feed 到新闻简报

1. 下载 RSS 或 Atom 的 XML。RSS 读取标题、链接、GUID、发布时间和 `description` 或 `content:encoded`。Atom 读取标题、原文链接、ID、发布时间和 `summary` 或 `content`。只有标题和有效原文链接的条目也能进入候选。
2. 按采集窗口筛掉过旧或未来的文章。同一主题下按 Feed 和条目 ID 过滤已处理文章，本批按原文链接去重。缺少 ID 时使用原文链接作为条目标识。
3. 给候选编上来源编号后交给模型筛选、改写和合并。程序校验模型返回的 diff，再用来源编号回填原文链接。标题型条目保留标题和链接。
4. 发布 Markdown 成稿。Feed 失败时在成稿末尾标注来源位置和原因。读者可从成稿打开原文，采集器只访问订阅地址。成稿通过只读 HTTP API 供 QQ Bot 等客户端读取。

## 离线采集和编辑

在项目根目录运行以下命令。示例使用本地 RSS 和 Atom 文件，按主题配置的 `feeds` 顺序一一对应。文章链接只用于成稿引用。

```sh
id=$(build/newsbrief topic add examples/offline/topic.toml)
build/newsbrief collect-offline "$id" examples/offline/editor.diff examples/offline/vendor.xml examples/offline/lab.xml
build/newsbrief topic status
```

首次运行输出 `published 1`。示例补丁合并两份固件报道、保留只有标题的工具公告并删除展会预告。再次运行输出 `empty`。换用另一主题 ID 可独立处理同一批材料。无日期的条目以本次观察时间进入窗口。

离线模型响应取自命令的第二个参数。传入空文件（或 `/dev/null`）保留草稿。草稿按 Feed 和条目顺序编号，每行格式为 `- [S01] | 标题 — 摘要`，无摘要时省略分隔符及摘要。合并报道时在竖线前列出多个引用。补丁必须以 `--- draft.md`、`+++ draft.md` 开头，并精确匹配草稿。若补丁无效，主题挂起，可用 `newsbrief topic status` 查看原因。修正补丁后，用 `newsbrief topic resume ID --no-collect` 解除挂起，再重新执行离线采集。

## DeepSeek 与通义千问

从手机使用云端开发环境时，把密钥填入该环境的 Secrets，并在运行服务的终端加载。若使用 GitHub Codespaces，在 GitHub 个人设置 → Codespaces → Secrets 添加变量、授权项目仓库，再重新启动 Codespace。

| 命令中的供应商 | 模型 | 运行环境变量 |
| --- | --- | --- |
| `deepseek` | `deepseek-flash` | `DEEPSEEK_API_KEY` |
| `qwen` | `qwen-plus`，阿里云百炼北京业务空间 | `DASHSCOPE_API_KEY`、`DASHSCOPE_WORKSPACE_ID`（控制台业务空间 ID） |

表中列出默认模型。要切换型号，在运行环境设置 `DEEPSEEK_MODEL` 或 `QWEN_MODEL`，值为该供应商控制台中的模型 ID。变量缺省或为空时使用表中默认值；更新运行环境后，下次执行 `collect` 时生效。

用新的主题和本地样本体验一次真实模型编辑。任选一个供应商执行。重复使用同一主题和同一批样本会触发去重；比较两家结果时分别创建主题。

```sh
id=$(build/newsbrief topic add examples/offline/topic.toml)
build/newsbrief collect "$id" deepseek examples/offline/vendor.xml examples/offline/lab.xml
# 选择千问时，把 deepseek 改为 qwen。
```

有真实订阅地址的主题可直接运行 `build/newsbrief collect "$id" qwen`，程序按配置下载 Feed。每次有候选时最多请求一次模型；只发送编辑指令与文本草稿，关闭思考模式。预算预检按序列化请求的 UTF-8 字节数、512 个模板余量 token 和预留输出量计算。单次输出上限取主题配置和 8192 的较小值。已发请求的供应商、计划槽及已知用量保存在 SQLite 的 `model_calls` 中，用量未知时为 NULL。

遇到预算不足、请求超时、响应截断或 diff 无效时，本次出刊停止。可用 `topic status` 查看挂起原因，修正后用 `topic resume ID` 解除挂起并立即补收一次。若准备手动重新执行 `collect`，用 `topic resume ID --no-collect` 先解除挂起。意外中断时，待确认的请求也会保留挂起标记。

官方接口文档见 [DeepSeek Chat Completions](https://api-docs.deepseek.com/api/create-chat-completion/) 和 [阿里云百炼](https://help.aliyun.com/zh/model-studio/deep-thinking/)。


## 每日定时采集

`newsbrief tick` 每个主题至多处理一次。日报的周期为一天，周报为七天，计划按 Asia/Shanghai 计算。定时出刊以最近一个到期时点为窗口终点，错过多期时只处理最近一期。启用或恢复补收的窗口截至触发时间。手动 `collect` 继续使用配置中的 `window_days`。

- `topic add` 和 `topic reload` 保存配置，待下一次 `tick` 检查首次启用或重新启用的主题。要立即检查指定主题，可执行 `topic enable ID`。
- `topic disable ID` 暂停采集。重新 `topic enable ID` 时，最近一个周期内成功采集过则等待下一个计划时点，否则补收一次。成功采集但无新条目也算成功。全部来源失败会发异常一期，并记下这次尝试。
- `topic resume ID` 解除错误挂起。主题已启用时，立即尝试一次补收。离线恢复可加 `--no-collect`，然后手动采集。
- 定时采集可在主题 TOML 中设置 `model_provider = "deepseek"` 或 `"qwen"`。省略时使用 `NEWSBRIEF_PROVIDER`，再省略时默认 DeepSeek。API 密钥沿用前面的环境变量。

### 安装生产版本和每日定时器

先按前面的步骤构建，然后在项目目录运行安装脚本：

```sh
sudo bash deploy/install.sh
```

脚本会安装 `/usr/local/bin/newsbrief` 和 systemd 单元，并在 `/etc/newsbrief` 下放置 `topic.example.toml`，仅首次创建 `topic.local.toml`。再次安装保留现有本地配置。也可把构建后的可执行文件路径作为脚本的第一个参数。

安装后的命令自动使用 release 模式，与 CMake 的构建类型独立。生产 `serve`、`tick` 和 `cleanup` 会检查 `/etc/newsbrief/topic.local.toml`。配置缺失或不可读时退出并报告路径。可用绝对路径 `NEWSBRIEF_CONFIG_DIR` 指定其他配置目录。默认数据库为 `/var/lib/newsbrief/newsbrief.sqlite3`，需要时可用 `NEWSBRIEF_DB` 指定已部署的数据库。

新部署先在 `/etc/newsbrief/topic.local.toml` 填入实际订阅源，再导入一次。已有数据库的部署可继续使用其中的主题。定时任务的模型环境变量由管理员写入 `/etc/newsbrief/newsbrief.env`。管理 CLI 和取稿服务应使用同一数据库及运行账号。

```sh
sudoedit /etc/newsbrief/topic.local.toml
sudo -u newsbrief /usr/local/bin/newsbrief topic add /etc/newsbrief/topic.local.toml
sudo systemctl daemon-reload
sudo systemctl enable --now newsbrief-tick.timer
systemctl list-timers newsbrief-tick.timer
```

示例主题默认暂停。要启用时，在带有模型环境变量的进程中以 `newsbrief` 账号执行 `topic enable ID`。生产配置文件由管理员导入，出刊仍使用 SQLite 中已导入的主题。

定时器默认每天北京时间 09:00 运行，并在错过触发后补跑。建议所有主题使用同一个出刊时刻，例如每天 09:00 或每周一 09:00。主题的计划时刻决定窗口终点，若某主题安排在每日检查之后，它会在下一次检查时处理。

### 为同机 QQ Bot 启动取稿服务

安装并导入主题后，启用 `newsbrief-api.service`。取稿服务与 `tick` 使用同一个 `newsbrief` 用户和默认数据库，只监听本机 `127.0.0.1:8080`。如果生产数据库另设了路径，请让两个 systemd 单元使用相同的 `NEWSBRIEF_DB`。取稿服务不需要模型密钥。

```sh
sudo systemctl daemon-reload
sudo systemctl enable --now newsbrief-api.service
curl -fsS http://127.0.0.1:8080/v1/topics
```

从列表找到 Steam 游戏折扣主题的 `topic_id`。将它填入 QQ Bot 的 `NEWSBRIEF_TOPIC_ID`。用 `curl -i http://127.0.0.1:8080/v1/topics/<topic_id>/issues/latest` 验证成稿，把 `<topic_id>` 换成实际值。返回 `no_issue` 表示主题已导入，尚无成稿。取稿服务可用 `journalctl -u newsbrief-api.service` 查看日志。
