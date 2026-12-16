# Token Burner

单纯消耗 token 的桌面软件。**不是压力测试**：单线程、一次只有一个在途请求、轮与轮之间还有间隔，没有并发洪峰，产出只有 `total_tokens` 这个数字一路往上爬。

两个形态，同一套燃烧逻辑：

| | 形态 | 适合 |
|---|---|---|
| **TokenBurner.exe** | 原生 Windows 桌面程序（C++ / Win32 / GDI+） | 日常用，双击即开 |
| burn.py | 命令行 | 脚本化、批量跑 |

---

## 桌面版

双击 `TokenBurner.exe`，不需要安装，不需要 .NET，不依赖任何运行库（只用系统自带的 gdiplus / winhttp）。

### 界面

- **左侧**：连接（API 地址、API Key、模型）、烧法单选列表、参数（单轮 token、放大倍数、轮间隔、最大轮数、预算、prompt 上限），底部是「单价与温度」折叠行。API 地址可直接填写，也可点字段右侧箭头从预设里挑（DeepSeek / OpenAI / Moonshot / Anthropic / Ollama / 离线模拟）；模型行右侧的「获取模型」会请求 `{API 地址}/models` 拉取列表（Anthropic 域名自动走 `/v1/models`），点选即可填入；地址留空则进入离线模拟，给出 3 个模拟模型名。
- **中央**：顶部指标带（累计消耗、本轮、速率、预计花费），下面是每轮 token 曲线（最后一点带悬浮明细），再下面是输入 / 输出构成
- **右侧**：本轮明细、最近轮次表、事件日志
- **顶部**：运行状态 + 暂停/继续 + 开始/停止；**底部**：当前配置、串行在途请求数、预算进度条。
- **输入框**：支持 `Ctrl+V` 粘贴（`Shift+Insert` 同效）、`Ctrl+C` 复制、`Ctrl+X` 剪切；右键弹出菜单（粘贴 / 复制 / 剪切 / 清空）。粘贴的换行与制表符会自动去掉，数字字段只保留数字与 `.` `-`。

窗口按 1600×1000 设计，随窗口大小等比缩放。设置会记在同目录的 `tokenburner.ini`，下次打开沿用。API Key 也在这个文件里，自己保管。

### 五种烧法

| 烧法 | 干什么 | 特征 |
|---|---|---|
| `fresh` | 每轮重置上下文 | 只烧输出，速率恒定，最省 |
| `echo` | 保留全部对话历史 | prompt 随轮次线性增长 |
| `stuff` | 上轮输出复制 N 份塞回去 | 按倍数放大 |
| `fork` | 命令模型「逐字复述全文再扩写」 | prompt 与输出一起涨 |
| `pyramid` | 上一轮整段对话 ×N 再发 | **每轮翻倍，最猛** |

`pyramid` + 放大倍数 4，实测 6 轮烧掉 30,659 token，第 3 轮单次请求就从 331 涨到 1,696。

### 先试不花钱

API 地址留空就是离线模拟，形状与真实响应一致但不联网。先把它跑通，确认曲线和计数符合预期，再填上真实地址和 Key。

### 安全阀

- **预算 token**：累计到这个数就停，0 = 不限
- **prompt 上限**：上下文超过就自动裁掉中间历史，不会把请求打爆
- **最大轮数**：跑够就停
- **轮间隔**：每轮之间等几秒
- **暂停 / 继续**：运行中可暂停，在途请求返回后停在轮与轮之间，继续后接着跑
- 遇到 429 / 5xx 指数退避，401 / 403 直接停

`pyramid` 是指数增长，预算拦不住最后一跳（这一轮已经发出去才记账）。真要控成本，把放大倍数降下来，或者用 prompt 上限当硬闸。

### 单价

填「单价 输入 / 输出」（美元 / 百万 token）才会显示花费。参考值：

| 模型 | 输入 | 输出 |
|---|---|---|
| gpt-4o-mini | 0.15 | 0.60 |
| deepseek-chat | 0.27 | 1.10 |
| claude-sonnet | 3.00 | 15.00 |

以官网为准。

### 自定义端点

在「API 地址」里直接填端点根地址（含 `/v1`），走 OpenAI 兼容协议；地址里包含 `anthropic` 时自动按 Anthropic 协议收发（`/v1/messages`，也接受只填域名的地址）。本机 Ollama 填 `http://127.0.0.1:11434/v1`，免 Key。

---

## 从源码构建

需要 MinGW-w64（g++）和 windres。

```powershell
cd cpp
powershell -ExecutionPolicy Bypass -File build.ps1
```

产物 `cpp/TokenBurner.exe`，约 800 KB。脚本最后会自动跑一次离屏渲染自检。

源码在 `cpp/`：`main.cpp`（燃烧逻辑 + WinHTTP + 极简 JSON + 窗口过程）、`ui_v2.inc`（界面布局与绘制，被 main.cpp 包含）、`app.rc`（图标与版本信息）。重新构建跑 `cpp/build.ps1`。

### 自检模式

```powershell
.\TokenBurner.exe --render-test   # 真跑 6 轮 fake，渲染成 render.png，统计写 render.txt
.\TokenBurner.exe --smoke         # 走 开始→跑→停止 的完整路径，结果写 smoke.txt
```

不依赖屏幕和窗口站，可以在无桌面环境验证。

---

## 命令行版

```powershell
python burn.py --provider fake --mode pyramid --rounds 6 --max-tokens 512
$env:DEEPSEEK_API_KEY = "sk-xxx"
python burn.py --provider deepseek --mode pyramid --stuff 4 --max-tokens 8192 --budget 20000000
```

参数见 `python burn.py --help`。报表写 `report.json`，明细追加 `burn.jsonl`。

`tests/mock_server.py` 是本地假 API 服务，用来验证两种报文的解析，不花真钱。
