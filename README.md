# Token Burner 3.0

Windows 桌面工具和 Python 命令行程序。逐轮调用语言模型，记录输入、输出、速率和预计费用。一次只发送一个请求，可离线模拟。

**[下载 Windows x64 单文件版](https://github.com/zhebsheep-star/token-burner/raw/refs/heads/main/TokenBurner.exe)** · [查看源码](cpp/) · [命令行](#命令行)

![Token Burner 3.0 完成 12 轮离线模拟后的实际界面](preview/ui-v3.png)

## 第一次运行

1. 在 Windows 10 1703 或更新版本上打开 `TokenBurner.exe`，无需安装其他运行库。
2. 选择左上角的「离线模拟」，保持 API 地址为空，点击「开始运行」。全新配置默认运行 12 轮，预算 100,000 tokens。截图使用示例单价，离线模拟不会联网或产生费用。
3. 在「消耗趋势」切换每轮和累计用量，悬停查看单轮数据。图表展示最近 60 轮，完整记录可在「轮次明细」翻页或导出 CSV。CSV 只写入统计数字和裁剪、估算标记。
4. 点击「重置」清空当前统计，保留连接和参数。开始下一次运行也会清空上一次记录，请先导出。

### 连接真实模型

选择 DeepSeek、OpenAI、Moonshot、Anthropic 或 Ollama 预设，也可直接填写兼容接口的根地址。确认地址和密钥后点击「获取」选择模型，或手动输入模型名。预设模型仅为示例，以账号可用列表为准。Ollama 本机地址一般为 `http://127.0.0.1:11434/v1`。

「高级设置」可以选择协议、填写提示词、调整温度，或设置每百万输入与输出 token 的美元单价。用量优先采用接口返回的统计，缺少计数时按文本估算。价格为零时对应部分不计入费用。

| 协议 | 请求路径 |
| --- | --- |
| 自动识别 | 域名含 anthropic 时使用 Messages。其他地址先调用 Chat，遇到明确提示改用 Responses 的 400 或 404 后切换 |
| Chat Completions | 根地址加 `/chat/completions` |
| Responses | 根地址加 `/responses`，读取 SSE 流 |
| Anthropic Messages | 域名或包含 `/v1` 的根地址，最终请求 `/v1/messages` |

**费用提醒**　在线运行会调用你选择的服务。单轮输出和输入上限按 token 填写，预算包含输入与输出。每次发送前按 UTF-8 字节数粗估输入，裁剪历史并缩小本次输出额度。服务商分词、隐藏用量和中途取消可能导致账单与显示值有差异，最后一轮仍可能超出预算。请在服务商侧另设费用限额。

- 最大轮数或预算填 0 取消该项限制。输入上限填 0 时仍有每轮约 400 万估算 token 的内存保护，桌面版最多保留最近 40 组完整对话。
- 暂停在当前请求结束后生效，停止会尝试取消在途请求。仅 429 和 5xx 响应会重试，最多三次。失败不计为已完成轮次。
- 桌面版关闭时将非密钥配置和提示词写入程序目录的 `tokenburner-v3.ini`。切换地址会清空密钥。首次升级可沿用旧配置，但需要重新填写密钥。**旧版 `tokenburner.ini` 可能含明文密钥，程序不会删除或上传它。**
- 快捷键支持 F5 开始或停止、空格暂停或继续、Ctrl+S 导出。编辑时 Tab 切换输入框，Enter 保存，Esc 放弃当前修改。

### 运行模式

| 模式 | 每轮如何构造输入 |
| --- | --- |
| Fresh · 每轮重置 | 从起始提示词重新开始 |
| Echo · 保留历史 | 延续上一轮对话 |
| Stuff · 复制输出 | 把上一轮回复按指定倍数放入提示词 |
| Fork · 复述扩写 | 要求模型复述此前内容并继续扩写 |
| Pyramid · 倍增历史 | 按指定倍数复制历史，输入用量可能迅速增长 |

## 命令行

需要 Python 3.10 或更高版本，只使用标准库。命令行的轮数、预算和时长默认均为 0，建议至少指定一个停止条件。

```powershell
python burn.py --provider fake --mode echo --rounds 6 --max-tokens 512 --budget 20000
python burn.py --help
```

`--provider` 支持 fake、openai、deepseek、moonshot、anthropic、ollama、custom。使用对应服务商的环境变量 `OPENAI_API_KEY`、`DEEPSEEK_API_KEY`、`MOONSHOT_API_KEY` 或 `ANTHROPIC_API_KEY`。自定义地址使用 `TOKEN_BURNER_API_KEY`。可用 `--wire openai`、`--wire responses` 或 `--wire anthropic` 指定协议。

每轮追加明细到 `burn.jsonl`，每五轮及退出时写入 `report.json`。按 Ctrl+C 后当前调用可能需要等待返回。根目录的「开烧-自检」批处理使用离线模式，「真烧-DeepSeek」会产生真实调用，运行前请检查批处理里的预算和参数。

## 构建和测试

将 MinGW-w64 的 g++ 和 windres 加入 PATH，或用 `-Toolchain` 指向工具链的 bin 目录。在仓库根目录运行以下命令。

```powershell
powershell -ExecutionPolicy Bypass -File .\cpp\build.ps1
powershell -ExecutionPolicy Bypass -File .\cpp\build.ps1 -Test
python -m unittest discover -s tests -v
```

普通构建会运行离线渲染、暂停与停止、隐藏窗口交互测试，并更新根目录可执行文件和 `preview/ui-v3.png`。`-Test` 还需要 Python，会在本机 127.0.0.1:18080 临时启动模拟服务，验证模型列表、三种协议、自动切换、断流和取消。测试不读取用户配置，不调用付费服务。

| 文件 | 职责 |
| --- | --- |
| [engine.hpp](cpp/engine.hpp) | 上下文、预算、重试和统计 |
| [api.hpp](cpp/api.hpp) 与 [json.hpp](cpp/json.hpp) | WinHTTP、SSE 和响应解析 |
| [config.hpp](cpp/config.hpp) | 预设、验证和本地设置 |
| [app.hpp](cpp/app.hpp) 与 [main.cpp](cpp/main.cpp) | 任务状态和窗口消息 |
| [dashboard.hpp](cpp/dashboard.hpp)、[draw.hpp](cpp/draw.hpp)、[controls.hpp](cpp/controls.hpp) | 布局、图表和交互 |
| [burn.py](burn.py) | 命令行入口和报表 |
