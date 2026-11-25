# 多主题 RSS 简报服务

支持手动读取在线或本地 Feed，使用 DeepSeek 或通义千问编辑 Markdown 成稿，再通过 HTTP 取稿。也可使用本地 diff 离线出刊。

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

```sh
export NEWSBRIEF_DB="$PWD/newsbrief.sqlite3"
mkdir -p topics
id=$(build/newsbrief topic add examples/daily.toml)
build/newsbrief topic export "$id" > "topics/$id.toml"
build/newsbrief topic status
build/newsbrief serve 8080
```

在另一终端运行 `curl http://127.0.0.1:8080/v1/topics` 查看主题。访问 `/v1/topics/{id}/issues` 可列出期号，追加 `/latest` 或 `/{正整数期号}` 可获取单期。新建主题的列表为空。

编辑导出的 TOML 后，运行 `build/newsbrief topic reload topics` 更新配置。按文件中的 topic_id 匹配，目录中各配置在同一事务提交。当前计划字段支持固定时分的每日和每周计划，例如 `0 9 * * *` 或 `0 9 * * 1`。手动运行 `build/newsbrief cleanup` 会按上海日期删除已过清理边界的成稿。

## 离线采集和编辑

在项目根目录运行以下命令。示例使用本地 RSS 和 Atom 文件，按主题配置的 `feeds` 顺序一一对应。文章链接只用于成稿引用。

```sh
id=$(build/newsbrief topic add examples/offline/topic.toml)
build/newsbrief collect-offline "$id" examples/offline/editor.diff examples/offline/vendor.xml examples/offline/lab.xml
build/newsbrief topic status
```

首次运行输出 `published 1`。示例补丁合并两份固件报道、保留只有标题的工具公告并删除展会预告。再次运行输出 `empty`。换用另一主题 ID 可独立处理同一批材料。无日期的条目以本次观察时间进入窗口。

离线模型响应取自命令的第二个参数。传入空文件（或 `/dev/null`）保留草稿。草稿按 Feed 和条目顺序编号，每行格式为 `- [S01] | 标题 — 摘要`，无摘要时省略分隔符及摘要。合并报道时在竖线前列出多个引用。补丁必须以 `--- draft.md`、`+++ draft.md` 开头，并精确匹配草稿。若补丁无效，主题挂起，可用 `newsbrief topic status` 查看原因。修正补丁后，用 `newsbrief topic resume ID` 解除挂起并重新执行离线采集。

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

遇到预算不足、请求超时、响应截断或 diff 无效时，本次出刊停止。可用 `topic status` 查看挂起原因，修正后用 `topic resume ID` 解除，再手动执行 `collect`。意外中断时，待确认的请求也会保留挂起标记。

官方接口文档见 [DeepSeek Chat Completions](https://api-docs.deepseek.com/api/create-chat-completion/) 和 [阿里云百炼](https://help.aliyun.com/zh/model-studio/deep-thinking/)。
