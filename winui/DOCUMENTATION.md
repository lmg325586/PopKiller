# 函数输入输出参考
> 基于当前 `master` 分支（Beta 0.12.4）代码由 AI 整理。

## AppSettings.h（配置读写）

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `IniPath()` | 无 | `std::wstring` | exe 同目录 `winui.ini` 路径 |
| `ReadInt(section, key, def)` | 段、键、默认值 | `int` | 读 ini（内存缓存，`WriteInt` 时同步更新；避免定时器高频读盘） |
| `WriteInt(section, key, value)` | 段、键、值 | `void` | 写 ini |

## RuleTypes.h（规则类型与工具）

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `Lower(s)` | 原串 | `std::wstring` | 小写化 |
| `RuleKey(r)` | 规则 | `std::wstring` | 规则唯一键；单条件与旧格式一致，多条件按各条件 key 排序后拼接（顺序无关） |

全局类型：
- `Rule{ isWhitelist, conditions, fromCommunity, enabled, comment }`；`conditions` 为 `std::vector<RuleCondition>`（**全部满足才命中，AND**；单条件即 size=1；UI 上限 4 个条件）；`enabled=false` 的规则保留在列表中但**不参与匹配**（`BuildRuleIndex` 跳过）；`comment` 为用户可见注释，不参与匹配与去重
- `RuleCondition{ field, mode, pattern }`
- `RuleField`: `Exe`, `Path`, `Title`, `Class`
- `MatchMode`: `Contains`, `Exact`, `Wildcard`, `RandomClass`（类名随机，忽略 pattern）
- 行格式支持多条件：`B:exe:exact:foo+title:contains:广告`；类名随机写作 `class:random`
- JSON：单条件写平铺 `field/mode/pattern`；多条件写 `conditions:[{field,mode,pattern}]`；停用规则额外写 `enabled:false`（缺省视为启用，兼容旧文件）；非空注释写 `comment`（可选，缺省为空）

## RuleStorage.h（规则 JSON 存储）

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `RulesPath()` | 无 | `std::wstring` | exe 同目录 `rules.json` 路径 |
| `WStringToUtf8(wstr)` | 宽串 | `std::string` | UTF-8 转换 |
| `Utf8ToWString(str)` | UTF-8 串 | `std::wstring` | 宽串转换 |
| `ReadFileToUtf8String(p, out)` | 路径、out | `bool` | 读文件为 UTF-8 |
| `WriteUtf8StringToFile(p, text)` | 路径、内容 | `bool` | 写 UTF-8 文件 |
| `ParseRuleLine(line, r)` | 旧格式行、out | `bool` | 兼容旧 ini 格式单行解析 |
| `ParseRulesFromJsonString(utf8_text, out)` | JSON 串、out | `bool` | 解析规则 JSON |
| `LoadRulesJson(out, removedOut)` | rules out、removed out | `bool` | 从 `rules.json` 加载 |
| `SerializeRules(rules, removed)` | 规则列表、墓碑列表 | `std::string` | 序列化为 JSON 串 |
| `SaveRulesJson(rules, removed)` | 规则列表、墓碑列表 | `bool` | 写入 `rules.json` |
| `EnsureDefaultRules()` | 无 | `void` | 首运行写默认规则（`Initialized` 标志） |

## LabelStorage.h（标注数据存储）

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `LabelsPath()` | 无 | `std::wstring` | exe 同目录 `labels.json` 路径 |
| `ExtractField(s, key)` | 日志行、字段名 | `std::wstring` | 从 `key=value` 格式提取字段 |
| `ParseLine(line)` | 日志行 | `Sample` | 解析日志行为训练样本 |
| `Load(out)` | out map | `void` | 从 `labels.json` 加载标注（异常时静默） |
| `Save(m)` | 标注 map | `bool` | 保存标注到 `labels.json` |
| `ExportJson(m)` | 标注 map | `std::string` | 导出为训练样本 JSON |
| `Clear(m)` | 标注 map | `void` | 清空标注缓存 |

全局类型：`Sample{ exe, title, class, raw, score, label, action, reason }`。

## PopupBlocker.h（拦截引擎核心）

### 全局状态

| 变量 | 类型 | 说明 |
|---|---|---|
| `Rules` | `std::vector<Rule>` | 规则列表（含社区规则） |
| `RulesMutex` | `std::mutex` | 规则读写锁 |
| `CommunityRemoved` | `std::vector<std::wstring>` | 社区规则删除偏好（墓碑） |
| `Running` | `std::atomic<bool>` | 引擎运行状态 |
| `Paused` | `std::atomic<bool>` | 暂停拦截状态 |
| `ShuttingDown` | `std::atomic<bool>` | 关闭中标志 |
| `PauseDeadlineMs` | `std::atomic<long long>` | 暂停截止时间戳（ms） |
| `PauseGen` | `std::atomic<int>` | 暂停代数（用于取消过期暂停） |
| `ForceBlock` | `bool` | 强制拦截（命中即关） |
| `SelfExeName` | `std::wstring` | 自身 exe 小写名 |
| `HeuristicMode` | `int` | 启发式模式（0关/1仅记录/2自动拦截） |
| `HeuristicThreshold` | `int` | 启发式拦截阈值（默认 70） |
| `VerboseLog` | `bool` | 详细日志开关 |
| `MLHeuristic` | `bool` | 机器学习识别开关（启发式灰区 35–95 由双模型投票决定是否拦截） |
| `ToastNotify` | `bool` | 拦截通知开关（默认开） |
| `LogContent` | `bool` | 记录弹窗正文到日志（默认关，读取见 WindowText.h） |
| `FullscreenGame` | `std::atomic<bool>` | 全屏游戏/应用检测缓存 |
| `GameMode` | `bool` | 游戏模式开关（全屏时拦截焦点窃取，默认关） |
| `kMLArbitrationLow` | `constexpr int` | ML 仲裁下限分数（35） |
| `kMLArbitrationHigh` | `constexpr int` | ML 仲裁上限分数（95） |
| `kCommunityRulesOkTtlMin` | `constexpr int` | 社区规则拉取成功后的免拉取时长（720 分钟） |
| `EnabledChangedCallback` | `std::function<void()>` | 拦截状态变更回调 |
| `CommunityRulesFetchCallback` | `std::function<void(bool, std::wstring)>` | 社区规则拉取完成回调 |
| `CommunityFetching` | `std::atomic<bool>` | 社区规则正在拉取（防止重复请求） |
| `BlockOccurredCallback` | `std::function<void(exeName, windowTitle, matchResult)>` | 拦截发生回调（用于 Toast 通知） |

### ⚠️ 重要：写规则只经 MutateRules

`Rules` / `CommunityRemoved` 只应通过 `MutateRules` 修改：它在持锁内完成「读-改-写 → 重建索引 → 落盘」，保证 `Rules` 与 `RulesIndexView` 原子一致，避免各处锁外「读-改-写」互相覆盖。

**切勿在持有 `RulesMutex` 时，或在 `MutateRules` 的 `mutate` 回调内调用 `MutateRules`/`SaveRules`**，二者都会再次获取 `RulesMutex` 导致死锁。

正确用法：
```cpp
// ✅ 正确：在临界区内基于最新 Rules 做增量
MutateRules([&](std::vector<Rule>& rules, std::vector<std::wstring>& removed) {
    rules.push_back(newRule);
});

// ❌ 错误：mutate 内再调用会取锁的写入口
MutateRules([&](std::vector<Rule>& rules, std::vector<std::wstring>&) {
    SaveRules(rules); // 死锁！
});
```

### 公共函数

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `LogPath()` | 无 | `std::wstring` | `blocklog.txt` 路径 |
| `FlushLog()` | 无 | `void` | 把日志缓冲立即落盘 |
| `ClearLog()` | 无 | `void` | 丢弃日志缓冲并截断 `blocklog.txt` |
| `WildcardMatch(str, pat)` | 目标串、模式 | `bool` | 大小写不敏感，支持 `*`/`?`；超长或多 `*` 的 pattern 退化为精确比较 |
| `InitSelfExeName()` | 无 | `void` | 置 `SelfExeName`（自身 exe 小写名） |
| `LooksLikePopup(hwnd)` | 窗口句柄 | `bool` | owner/toolwin/不可调且无最小化 |
| `MutateRules(mutate)` | `fn(vector<Rule>&, vector<wstring>&)` | `void` | 唯一写入口：持锁读-改-写 + 重建索引 + 落盘 |
| `SaveRules(newRules)` | 规则列表 | `void` | 全量替换壳（内部走 `MutateRules`） |
| `AddWhitelistExe(exe)` | exe 名 | `bool` | 添加白名单进程（去重） |
| `SyncFromSettings()` | 无 | `void` | 刷新所有配置缓存（含 ToastNotify） |
| `StartEngine()` | 无 | `void` | 开启拦截标准流程：`SyncFromSettings()` → 惰性加载 ML → `Start()` |
| `Sha256Hex(buf)` | IBuffer | `std::wstring` | 计算 SHA256 十六进制串（小写） |
| `ParseExpectedSha(text)` | UTF-8 文本 | `std::wstring` | 从响应文本解析期望的 SHA256 |
| `FetchCommunityRulesAsync()` | 无 | `IAsyncAction` | 联网拉取社区规则并合并（SHA256 校验）；成功时把时间戳写入 ini（`Blocker/CommunityRulesFetchedAt`），失败不写（由页面「重试」按钮立即重试） |
| `ShouldFetchCommunityRules()` | 无 | `bool` | 是否需要拉取：从未成功、或上次成功超过 12 小时才返回 true（进入拦截页时用它节流） |
| `CommunityRulesStatusText()` | 无 | `std::wstring` | 跳过拉取时页面显示的状态文案（刚刚 / N 小时前检查过更新） |
| `FetchModelUpdateCheckAsync()` | 无 | `IAsyncAction` | 抓远端 `StaticML/popup_models.json` 与本地模型版本比较；结果经 `ModelUpdateCheckCallback(state,remote,local,msg)`（0 已最新/1 有更新/-1 失败） |
| `ApplyModelUpdateAsync()` | 无 | `IAsyncAction` | 下载 rf/lr 模型，按清单 `sha256` 校验后写入数据目录的 `StaticML\` 并重载 ML；结果经 `ModelUpdateApplyCallback(ok,msg)` |
| `Start()` | 无 | `void` | 启动钩子线程（`Running` 置位） |
| `Stop()` | 无 | `void` | `WM_QUIT` + join 线程 |
| `PauseForMinutes(minutes)` | 分钟数 | `void` | 暂停拦截指定分钟，后台线程自动恢复 |
| `ResumeNow()` | 无 | `void` | 立即恢复拦截（取消暂停） |
| `InFullscreenGame()` | 无 | `bool` | 只读全屏缓存；缓存由工作线程刷新（游戏模式开启时 250ms、关闭时 5s 一次 `SHQueryUserNotificationState`，**且**前台窗口须铺满屏幕，见 `ForegroundCoversMonitor`），避免 out-of-context 回调读到弹窗切换后的前台状态；游戏模式下 `EVENT_OBJECT_SHOW` 到达且缓存为假时，在回调里就地补采样一次，消除刚进全屏的轮询盲区 |
| `ForegroundCoversMonitor()` | 无 | `bool` | 前台窗口矩形须 ≥ 所在显示器 95%×95%，用于剔除启动画面、繁忙态、演示模式等 `QUNS_*` 误报 |
| `WinEventProc(hook, event, hwnd, idObject, idChild, thread, time)` | 事件参数 | `void` | 入口：过滤 →（游戏模式且缓存为假时，`EVENT_OBJECT_SHOW` 先就地补采样全屏状态）→（引擎运行且全屏时：`EVENT_OBJECT_SHOW`/`EVENT_SYSTEM_FOREGROUND` 的新建非白名单顶层窗 → 隐藏并尝试恢复前台；判定先查 `IsNewlyCreated` 再查基础设施与规则）→ 评估 → 执行 → 日志 → 通知（Toast 投递 UI 线程发送） |

### detail 命名空间

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `GetProcessName(hwnd)` | 句柄 | `std::wstring` | 小写 exe 名（走 `GetProcInfo` 进程缓存） |
| `GetProcessPath(hwnd)` | 句柄 | `std::wstring` | 小写完整路径（走 `GetProcInfo` 进程缓存） |
| `IsProtected(hwnd)` | 句柄 | `bool` | 自身 + 系统进程 + 浏览器白名单 |
| `GetTitle(hwnd)` | 句柄 | `std::wstring` | 小写标题（动态长度） |
| `GetClass(hwnd)` | 句柄 | `std::wstring` | 小写类名 |
| `EvalCondition(c, target)` | 条件、该字段取值 | `bool` | 单条件求值（含类名随机） |
| `Match(hwnd)` | 句柄 | `int` | 0=未命中 1=白 2=黑；多条件/类名随机规则线性 AND 扫描 |
| `Log(s)` | 日志行 | `void` | 写入内存缓冲，达 64KB 或 `FlushLog` 时落盘；新文件/空文件/超 1MB 时截断并写 BOM |
| `PassEventFilter(hwnd, idObject, idChild)` | 句柄、对象、子ID | `bool` | 事件预过滤（跳过自身/非窗口/对象） |
| `IsInfraWindow(hwnd)` | 句柄 | `bool` | 基础设施窗口判定（类名命中 `IsInfraClass`、崩溃报告对话框、覆盖层进程或尺寸为 0）；焦点窃取分支用它跳过拖影/提示/IME/系统遮罩/GameBar/RTSS |
| `IsOverlayProcess(exe)` | 小写 exe 名 | `bool` | 游戏覆盖层进程：`gamebar*`、`rtss.exe`、`rtsshooksloader*` —— 全屏游戏时其新建窗口不算焦点窃取 |
| `EvaluateWindow(hwnd, idEventTime)` | 句柄、事件时间 | `EventVerdict` | 综合评估：规则匹配+启发式+ML+raw |
| `WriteEventLog(hwnd, idEvent, v)` | 句柄、事件、评估结果 | `void` | 写日志（含启发式明细+raw+ml） |
| `HideWindow(hwnd)` | 句柄 | `void` | 同步隐藏（`SetWindowPos` + `SWP_HIDEWINDOW`，不等目标消息循环） |
| `RequestCloseWindow(hwnd)` | 句柄 | `void` | 投递 `WM_CLOSE`，不等待目标处理 |
| `EnforceBlock(hwnd)` | 句柄 | `void` | 隐藏 + 请求关闭；拦截路径改为拆开调用，以便在隐藏后、销毁前读一次正文 |
| `IsNewlyCreated(hwnd, withinMs)` | 句柄、阈值(默认 5000ms) | `bool` | 进程创建时间是否在阈值内（走 `GetProcInfo` 缓存） |
| `EnforceFocusSteal(hwnd)` | 句柄 | `void` | 焦点窃取：去置顶 + 同步隐藏（同一次 `SetWindowPos`）+ `WM_CLOSE` |
| `MakeFocusStealVerdict()` | 无 | `EventVerdict` | 构造 `reason=focus_steal`、`action=block` 的评估结果 |
| `ThreadMain(lp)` | 无 | `DWORD` | 挂 SHOW/FOREGROUND 双钩子 + 消息循环 |
| `WinEventProc(hook, event, hwnd, idObject, idChild, thread, time)` | 事件参数 | `void` | 入口：过滤→（全屏游戏且非基础设施窗口的焦点窃取分支）→评估→（拦截时先隐藏，开启「记录弹窗内容」则读一次正文）→日志→关闭→通知（Toast 投递 UI 线程发送） |

输出结构：`EventVerdict{ action, reason, detail, shouldBlock, shouldLog, matchResult }`。

## WindowText.h（弹窗正文读取）

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `Read(hwnd)` | 窗口句柄 | `std::wstring` | 读取弹窗正文：UIA（Name → Value → TextPattern，均先探测再取）失败后回退 `EnumChildWindows` + `SendMessageTimeout(WM_GETTEXT)`；整次预算 120ms，超时/失败返回空串 |
| `Sanitize(s)` | 原始文本 | `std::wstring` | 换行/制表符压空格、折叠连续空格、截断到 200 字符 |
| `GetUia()` | 无 | `IUIAutomation*` | 首次调用创建 UIA 客户端（MTA），连接/事务超时各 200ms；失败返回 null |
| `ReadElement(el)` | UIA 元素 | `std::wstring` | 单元素文本：先查 `IsValuePatternAvailable` / `IsTextPatternAvailable` 再取，避免对不存在的模式发起调用 |
| `ReadViaUia(hwnd, startTick)` | 句柄、起始时刻 | `std::wstring` | 最多遍历 12 个元素，每次迭代检查剩余预算 |
| `ReadViaMessages(hwnd, startTick)` | 句柄、起始时刻 | `std::wstring` | 最多枚举 8 个子窗口，单个 `SendMessageTimeout` 40ms 且 `SMTO_ABORTIFHUNG` |

约束：只应在拦截路径（窗口已隐藏、尚未销毁）调用；本模块不抛异常，任何失败都退化为空串，日志里不出现 `content=`。

## HeuristicScorer.h（启发式打分）

### detail 命名空间

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `Lower(s)` | 原串 | `std::wstring` | 小写化（独立副本） |
| `GetProcessPath(hwnd)` | 句柄 | `std::wstring` | 小写完整路径 |
| `GetTitle(hwnd)` | 句柄 | `std::wstring` | 小写标题 |
| `GetClass(hwnd)` | 句柄 | `std::wstring` | 小写类名 |
| `IsUserIdle(evTime)` | 事件时间 | `float` | 计算用户空闲秒数 |
| `GetProcInfo(pid)` | 进程 ID | `ProcInfoEntry` | 进程信息缓存（exe 名 / 路径 / 创建时间，TTL 20s）：替代每次事件重复 `OpenProcess`；`GetProcessName`/`GetProcessPath`/`ProcCreateTime`/`ProcessAgeSeconds` 均走它 |
| `IsFarFromMouse(rc, scale)` | 窗口矩形、DPI 缩放(DPI/96) | `float` | 判断窗口距鼠标是否超过 300 *逻辑*像素（按 DPI 归一） |

### 公共结构

| 结构 | 说明 |
|---|---|
| `Weights` | 21 项权重配置表（`g_weights` 全局实例） |
| `Features` | 21 项特征结构（含 `path`、`cls` 等 wstring 字段） |

### 公共函数

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `DigitRatio(s)` | 串 | `float` | 数字占比 |
| `HexRatio(s)` | 串 | `float` | 十六进制字符占比 |
| `ProcessAgeSeconds(hwnd)` | 句柄 | `float` | 进程年龄秒，失败 -1（走 `GetProcInfo` 缓存） |
| `GetSignatureStatus(path)` | 路径 | `SignatureStatus` | 三态 `Unknown/Signed/Unsigned`；永不阻塞，未命中即入队并返回 `Unknown` |
| `IsFileSignedCached(path)` | 路径 | `bool` | 兼容包装：仅“已确认签名”为 true，`Unknown` 亦为 false |
| `ExtractFeatures(hwnd, evTime)` | 句柄、事件时间 | `Features` | 21 项特征（含 `path`、`cls`） |
| `BuildRawBits(f, rc, evTime)` | 特征、窗口矩形、事件时间 | `std::wstring` | 21 位 T/F/U 特征串：`raw[14]`=`unsigned`（T 未签名/F 已签名/U 未知），含空闲/鼠标距离/父进程/同前台 |
| `ScoreWindow(f, detail&)` | 特征、明细串(out) | `int` | ≥0 分数；硬过滤时返回 0 且 detail 为 skip 标记 |
| `IsInfraClass(cls)` | 小写类名 | `bool` | 基础设施类（工具提示 `tooltips_class32`、WinUI 3 的 `MicrosoftWindowsTooltip` 与 `Microsoft.UI.Content.PopupWindowSiteBridge`、IME/拖影 `dragvisualwindow`/`#32768`/系统遮罩/启动画面 `*splash*` 等）——`ScoreWindow` 与焦点窃取共用同一份名单；其中两个 WinUI 3 类与 `tooltips_class32`/`dragvisualwindow`/`sysshadow` 需进程可信（系统目录或签名）才跳过 |
| `IsCrashReporterDialog(cls, path)` | 小写类名、小写路径 | `bool` | 类名 `#32770` 且进程为 `werfault.exe` / `dwwin.exe` / `werfaultsecure.exe` 时视为崩溃报告对话框（其余 `#32770` 仍正常评估） |

全局状态：`g_weights`（权重表）、`SigCache`。
输出结构：`Features{ hasOwner, toolWin, topmost, noActivate, resizable, hasMinMax, captionSysmenu, wDip, hDip, dpiScale, titleEmpty, titleKwHits, clsHexRatio, pathTemp, pathRoaming, procAgeSec, userIdle, farFromMouse, parentExplorer, parentSystem, parentUnknown, sameProcAsPrevForeground, path, cls }`（均为 float + 2 个 wstring；`wDip/hDip` 为按窗口 DPI（`GetDpiForWindow`）归一的逻辑像素，`farFromMouse` 亦按 DPI 归一；`parent*` 为父进程/启动者类别，`sameProcAsPrevForeground` 为“弹窗进程 == 本事件前的前台进程”）。

签名与父进程：`raw` 的 `unsigned` 位与打分共用 `GetSignatureStatus`（`Unknown` 不计权、也不再伪造成 F）；父进程名优先取 Toolhelp 快照自带的 `szExeFile`（可覆盖系统/提权父进程），仅当父进程已退出、不在快照中时才回退 `OpenProcess`。引擎 `Start()` 时即预热签名缓存。

## HeuristicML.h（静态机器学习）

### detail 命名空间

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `Lower(s)` | 原串 | `std::wstring` | 小写化（独立副本） |
| `GetTitle(hwnd)` | 句柄 | `std::wstring` | 小写标题 |
| `GetClass(hwnd)` | 句柄 | `std::wstring` | 小写类名 |
| `GetProcessName(hwnd)` | 句柄 | `std::wstring` | 小写 exe 名 |

### MLEngine 类

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `GetInstance()` | 无 | `MLEngine&` | 单例 |
| `IsEnabled()` | 无 | `bool` | 模型是否加载成功 |
| `EnsureLoaded()` | 无 | `bool` | 首次调用时加载两个 ONNX 模型 |
| `Predict(hwnd, evTime, prevForegroundPid)` | 句柄、事件时间、前一前台 pid | `bool` | 双模型 AND 投票：true=弹窗 |
| `ExtractFeatures(hwnd, features&)` | 句柄、特征数组(out) | `bool` | 提取 27 维特征到 float 数组 |
| `StaticModelVersion()` | 无 | `std::wstring` | 只读数据目录 `StaticML/popup_models.json` 的版本号（不加载 ONNX） |
| `Version()` | 无 | `std::wstring` | 已加载模型的版本号（来自清单，用于展示/日志） |
| `Reload()` | 无 | `void` | 模型文件更新后重置会话并重新加载 |

全局状态：`GOOD_EXES`（27 个正常软件白名单数组）。
模型文件：`popup_rf.onnx`（随机森林）、`popup_lr.onnx`（逻辑回归），位于数据目录的 `StaticML\`（受保护安装为 `%LOCALAPPDATA%\PopKiller\data\StaticML\`，首次从程序目录复制）。

## FilePicker.h（公共文件选择器）

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `GetAppHwnd()` | 无 | `HWND` | 获取主窗口句柄（通过 App::window） |
| `PickJsonFile(save)` | true=保存 false=打开 | `std::wstring` | 弹出 JSON 文件选择对话框，取消返回空串 |

## WindowPicker.h（窗口拾取）

不创建全屏覆盖窗口（避免触发系统全屏应用检测导致任务栏/勿扰模式切换），改用 `WH_MOUSE_LL` + `WH_KEYBOARD_LL` 低级钩子跟踪指针；只显示目标大小的置顶高亮框与跟随光标的十字准星小窗，全程不切前台/不抢焦点。

### detail 命名空间

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `FrameProc(h, msg, wp, lp)` | 消息 | `LRESULT` | 处理 `WM_APP+1` 投递的选中结果（`DeliverPending`），其余 `DefWindowProc` |
| `EnsureFrame()` / `PaintFrame()` / `MoveFrame()` | 无 | `void` | 建/画/定位目标高亮框（置顶、点击穿透、不激活） |
| `EnsureCross()` / `PaintCross()` / `MoveCross(pt)` | 指针坐标 | `void` | 建 40×40 跟随光标的十字准星小窗（首次绘制缓存，之后仅 `SetWindowPos` 移动） |
| `IsPickerTarget(h, pt)` | 窗口、坐标 | `bool` | 目标过滤：可见/未最小化/未禁用/不含 `WS_EX_TRANSPARENT`、非本进程/桌面/Shell、矩形包含该点、通过 `PopupBlocker::detail::IsInfraWindow` 基础设施硬过滤 |
| `FindTargetAtPoint(pt)` | 指针坐标 | `HWND` | `WindowFromPoint` 快速路径；命中基础设施/自身时按 Z 序向下找第一个有效窗口 |
| `UpdateTarget(pt)` | 指针坐标 | `void` | 悬停窗口未变时快速返回，否则重找目标并移动高亮框 |
| `Finish(commit)` | 是否提交 | `void` | 摘钩/隐藏高亮框与十字、复位状态；commit 时经 `WM_APP+1` 投递结果（避免在钩子回调里改 XAML） |
| `MouseProc(nCode, wp, lp)` | 低级鼠标事件 | `LRESULT` | 移动更新目标/十字；点击模式左键按下提交并吞掉该点击；拖动模式左键松开提交；右键取消 |
| `KeyProc(nCode, wp, lp)` | 低级键盘事件 | `LRESULT` | ESC 取消并吞掉按键 |

### 公共函数

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `Start(mainHwnd, cb, drag=false)` | 主窗口句柄、回调、是否拖动模式 | `void` | 安装低级鼠标/键盘钩子；拖动模式要求左键仍按住 |
| `Cancel()` | 无 | `void` | `Finish(false)`，摘钩并隐藏 |

输出结构：`PickResult{ exe, processPath, title, className, hwnd }`。

## AutoStart.h（开机自启）

| 函数 | 输入 | 输出 | 说明 |
|---|---|---|---|
| `Mode()` | 无 | `StartupMode` | 查询关闭、普通自启或 PopKiller 管理的管理员自启 |
| `SetMode(mode, hwnd)` | 模式和窗口句柄 | `Change` | 切换模式并确认结果。失败时保留原模式，原因回给界面提示 |
| `SyncPath()` | 无 | `void` | 刷新普通自启的程序路径 |

普通自启使用当前账户的注册表启动项。管理员自启使用绑定该账户的登录任务。程序根据任务描述、启动配置和访问权限确认管理范围，手动任务由 Windows 任务计划程序管理。管理员自启要求程序装在安装器保护的目录中，失败时返回 `Step::Unprotected`。

## TrayIcon.h（系统托盘）

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `Init(hwnd)` | 主窗口句柄 | `void` | 初始化托盘模块 |
| `Add()` | 无 | `void` | 创建托盘图标（NOTIFYICONDATA） |
| `Remove()` | 无 | `void` | 删除托盘图标 |
| `HideToTray()` | 无 | `void` | 隐藏主窗口到托盘，最小化工作集 |
| `Restore()` | 无 | `void` | 从托盘恢复主窗口 |
| `ToggleBlocker()` | 无 | `void` | 切换拦截开关，更新托盘状态 |
| `UpdateTrayState()` | 无 | `void` | 根据运行/暂停状态更新托盘图标与提示文本 |
| `Handle(msg, wp, lp)` | 消息参数 | `bool` | 处理托盘消息（左键恢复/右键菜单） |

全局常量：`WM_TRAYICON`, `IDM_SHOW`, `IDM_EXIT`, `IDM_TOGGLE`, `IDM_PAUSE_*`, `IDM_RESUME`。
全局状态：`Hwnd`, `Visible`, `OnHideToTray`, `OnRestoreFromTray`, `OnExitRequested`, `IconNormal`, `IconGray`。

## CrashpadReport.h（崩溃转储，基于 Crashpad）

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `Init()` | 无 | `bool` | 启动同目录 `crashpad_handler.exe`，数据库为数据目录的 `crashpad\`（受保护安装为 `%LOCALAPPDATA%\PopKiller\data\crashpad\`，取不到才回退 `<exe 目录>\crashpad`），带 `--no-upload`；同时把 CrashpadInfo 的 `system_crash_reporter_forwarding` 设为 `kEnabled`（崩溃也转发给系统崩溃报告器/WER）；handler 缺失时静默禁用 |
| `ReportFatal(reason)` | 原因文本 | `void` | 写 `crash.log`，用 `DumpWithoutCrash` 取一份快照，提示用户后结束进程 |
| `WriteCrashLog(line)` | 文本 | `void` | 追加 `crash.log`（UTF-8、带时间戳） |
| `LogPendingReports()` | 无 | `void` | 启动时把上次未处理的 dump 数量记进 `crash.log`，不弹窗打扰 |

原生崩溃由 Crashpad handler 生成标准 minidump，不再使用 `MiniDumpWriteDump`。`App::App()` 调用 `Init()`；XAML `UnhandledException` 走 `ReportFatal()`（Release 亦生效）。

构建依赖 Crashpad 预编译包，默认路径 `$(MSBuildThisFileDirectory)..\..\Crashpad_Windows_x64_v0.3.0`，可用 `-p:CrashpadRoot=<path>` 覆盖；链接 `bin\client.lib`，构建后事件把 `crashpad_handler.exe` 复制到输出目录。

## AppTheme.h（主题与标题栏）

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `ApplyTitleBar(titleBar)` | `AppWindowTitleBar` | `void` | 依 `ThemeIndex`（1=Mica）与 `TitleBarElement.ActualTheme()` 应用标题栏背景、前景与按钮颜色 |

全局状态：`ThemeIndex`（材质，0 普通/1 Mica）、`TitleBarElement`（标题栏容器，用于取 `ActualTheme`）。

### 同文件 namespace DarkMode（原生深色菜单）

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `Init()` | 无 | `void` | 创建窗口前调用，`SetPreferredAppMode(AllowDark)` 让原生弹出菜单跟随系统主题 |
| `ApplyToWindow(hwnd)` | 窗口句柄 | `void` | 让该窗口的原生控件启用深色 |
| `RefreshMenus()` | 无 | `void` | 系统主题变化时刷新菜单主题缓存 |

动态加载 `uxtheme.dll` 序号导出：135（SetPreferredAppMode）、133/145（AllowDarkModeForWindow[WithParentFallback]）、136（FlushMenuThemes）。

## MainWindow.xaml.cpp（主窗口）

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `NavView_SelectionChanged(sender, args)` | 导航视图选中 | `void` | 根据 tag 导航到对应页面 |
| `NavigateFrameToTag(tag, force)` | 页面 tag 字符串、是否强制重建 | `void` | ContentFrame 导航（Home/Blocker/BlockLog/Settings）；托盘还原传 `force=true` 强制重建 |
| `NavigateFrame(target, force)` | 目标页面类型、是否强制重建 | `void` | 幂等导航：已停在该页时直接返回；`force` 时总是重建（托盘还原时内容区已被置空） |
| `NavigateToTag(tag)` | 页面 tag 字符串 | `void` | 外部调用入口（托盘菜单等），同步选中 NavView |

## HomePage.xaml.cpp（主页）

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `RootPointerMoved(sender, e)` | 指针移动 | `void` | 更新 4 张卡片的辉光位置 |
| `RootPointerExited(sender, e)` | 指针离开 | `void` | 隐藏辉光 |
| `GoToBlocker_Tapped(sender, e)` | 卡片点击 | `void` | 导航到弹窗拦截页 |
| `GoToSettings_Tapped(sender, e)` | 卡片点击 | `void` | 导航到设置页 |
| `EnableEngine_Click(sender, e)` | 按钮 | `void` | 快捷开启拦截：写 `Enabled` + `StartEngine()` |
| `RefreshEngineStatus()` | 无 | `void` | 刷新引擎状态文本（运行中/已暂停/已关闭）与快捷按钮可见性 |
| `StatusTimer_Tick(sender, e)` | 定时器 | `void` | 每秒刷新引擎状态 |
| `~HomePage()` | 无 | - | 停止状态定时器 |

## PopupBlockerPage.xaml.cpp（规则页）

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `ReloadRulesFromEngine()` | 无 | `void` | 从引擎重新加载规则到本地缓存 |
| `RefreshList()` | 无 | `void` | 按 `m_searchText` 重建列表（代码生成行：行首启用开关 + 规则文本），更新 `m_visibleIndex` 映射 |
| `Save()` | 无 | `void` | 四段式写回 ini，清理多余 `RuleN` |
| `EnableToggle_Toggled(sender, args)` | 开关 | `void` | 写 `Enabled`，开则 `StartEngine()`、关则 `Stop()` |
| `CommunityRulesToggle_Toggled(sender, args)` | 开关 | `void` | 写社区规则开关，触发拉取 |
| `UpdateCommunityStatus(ok, msg)` | 成功标志、消息 | `void` | 更新社区规则状态文本与重试按钮 |
| `RetryFetchButton_Click(sender, args)` | 按钮 | `void` | 重新拉取社区规则 |
| `EditRule_Click(sender, args)` | 按钮 | `void` | 打开「编辑规则」对话框（选中 / 右键 / 双击三个入口） |
| `AddRule_Click(sender, args)` | 按钮 | `void` | 冲突检测（`FindConflictingRule`）：有冲突则不新增，弹确认框询问是否编辑冲突规则；否则插入→`Save`→刷新 |
| `FindConflictingRule(conds, listType, excludeReal)` | 条件集合、名单类型、排除下标 | `size_t` | 在 `m_rules` 中查找同内容但相反名单类型的规则，返回真实下标（`kInvalidIndex` 表示无冲突） |
| `SelectRuleByRealIndex(real)` | 真实索引 | `void` | 选中并滚动到该规则（必要时清空搜索以显示） |
| `PromptConflictEdit(real)` | 真实索引 | `IAsyncAction` | 弹「规则冲突」确认框；确认后重置添加栏并打开冲突规则的编辑框 |
| `DeleteRule_Click(sender, args)` | 按钮 | `void` | 经 `m_visibleIndex` 映射删除 |
| `RuleToggle_Toggled(sender, args)` | 行内开关 | `void` | 按 `Tag` 定位真实规则并翻转 `enabled`（`MutateRules` 持久化 + 重建索引），停用不删除 |
| `Pick_Click(sender, args)` | 按钮 | `void` | 高级模式「选取窗口」：启动点击拾取器，回填输入框与 PickInfo（含启发式评分/ML 判定） |
| `AdvancedMode_Changed(sender, args)` | 复选框 | `void` | 切换普通/高级添加模式，写 `Blocker/AddRuleAdvanced` 并应用显隐 |
| `ApplyAddRuleMode()` | 无 | `void` | 按 `m_advancedAdd` 显隐条件编辑/注释/选取按钮与普通模式拖动面板，清空临时条件与 PickInfo |
| `DragPick_PointerPressed(sender, args)` | 指针事件 | `void` | 普通模式按住拖动按钮：确认左键按下并延后一帧启动拖动选窗 |
| `BeginSimpleDragPick()` | 无 | `void` | 确认左键仍按住，调用 `WindowPicker::Start(..., drag=true)` |
| `ApplySimplePick(exe, title)` | 进程名、标题 | `void` | 普通模式回填「进程 精确」单条件并显示识别结果 |
| `SearchInput_TextChanged(sender, args)` | 文本 | `void` | 记录待应用搜索词，200ms 防抖后 `RefreshList`（避免每敲一键重建所有行） |
| `OpenIO_Click(sender, args)` | 按钮 | `void` | 导航到规则导入导出页 |

## RuleIOPage.xaml.cpp（导入导出页）

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `BackButton_Click(sender, args)` | 按钮 | `void` | 返回上一页 |
| `ExportButton_Click(sender, args)` | 按钮 | `void` | 选择保存路径→按选项过滤→写 JSON→显示结果 |
| `ImportButton_Click(sender, args)` | 按钮 | `void` | 选择文件→解析→去重合并→保存→显示结果 |

## SettingsPage.xaml.cpp（设置页）

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `LicenseLink_Click(sender, args)` | 链接 | `void` | 导航到许可证页 |
| `PrivacyLink_Click(sender, args)` | 链接 | `void` | 导航到隐私声明页 |
| `ThemeComboBox_SelectionChanged(sender, args)` | 下拉 | `void` | 写主题、应用背景与标题栏 |
| `ForceBlockToggle_Toggled(sender, args)` | 开关 | `void` | 写 `ForceBlock` 并同步引擎 |
| `HeuristicModeCombo_SelectionChanged(sender, args)` | 下拉 | `void` | 下标↔模式映射（0/2/1）写 ini + Sync |
| `VerboseLogToggle_Toggled(sender, args)` | 开关 | `void` | 写 `VerboseLog` + Sync |
| `AutoStartCombo_SelectionChanged(sender, args)` | 模式选择 | `void` | 调用 `AutoStart::SetMode` |
| `MLHeuristicToggle_Toggled(sender, args)` | 开关 | `void` | 写 `MLHeuristic` + Sync |
| `ToastNotifyToggle_Toggled(sender, args)` | 开关 | `void` | 写 `ToastNotify` + 同步引擎变量 |
| `GameModeToggle_Toggled(sender, args)` | 开关 | `void` | 写 `GameMode` + 同步引擎变量（默认关） |
| `CheckModelButton_Click(sender, args)` | 按钮 | `void` | 手动触发 ML 模型更新检查 |
| `RefreshModelVersion()` | 无 | `void` | 从数据目录 `StaticML/popup_models.json` 刷新“关于”里的模型版本 |

## PrivacyPage.xaml.cpp（隐私声明页）

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `BackButton_Click(sender, args)` | 按钮 | `void` | 返回上一页 |

正文在构造函数中以 `PrivacyText().Text(...)` 写入（本地数据 / 网络请求 / 不收集 / 你的控制 四节）。由设置页「关于 → 隐私声明」进入。

## BlockLogPage.xaml.cpp（日志页）

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `ReloadFromFile()` | 无 | `void` | 从 `blocklog.txt` 逐行解析并按「动作\|原因\|进程\|标题」聚合为 `LogGroup`；把 `m_lastFileSize` 对齐到已消费字节（空文件归零，避免清空/轮转后增量失配） |
| `ApplyFilter()` | 无 | `void` | 按当前结果标签+依据标签+搜索词过滤分组，重建卡片列表 |
| `Load(force)` | `bool`（默认 `false`） | `void` | 先 `FlushLog`；`force` 为真或文件写入时间变化时重载并应用过滤。清空/轮转/标注/刷新等主动场景传 `true`，不靠改 `m_lastWrite` 触发重载 |
| `Filter_Changed(sender, args)` | 下拉 | `void` | 切换结果/依据筛选→ApplyFilter |
| `Search_Changed(sender, args)` | 文本 | `void` | 更新搜索词→ApplyFilter |
| `Timer_Tick(sender, args)` | 定时器 | `void` | 自动刷新日志（1 秒间隔；日志含焦点窃取等事件） |
| `Refresh_Click(sender, args)` | 按钮 | `void` | 手动刷新 |
| `Clear_Click(sender, args)` | 按钮 | `void` | 先弹 `ContentDialog` 确认，确认后清空日志文件 |
| `RowChevronClick(sender, args)` | 卡片箭头 | `void` | 展开/折叠该条日志（箭头旋转 180°） |
| `RowHeadTapped(sender, args)` | 卡片主体 | `void` | 点击卡片任意位置展开/折叠（箭头按钮自己处理点击，不重复触发） |
| `OpenRules_Click(sender, args)` | 展开区链接 | `void` | 导航到「弹窗拦截」规则页 |
| `BuildRow(gidx)` | 分组下标 | `RowUi` | 构建单条日志卡片：图标 + 标题/时间 + 原因标签 + 箭头；**展开区控件（`InfoBar`/详细信息/说明/链接/事件记录）延迟到首次展开时由 `EnsureExpandUi` 创建**，避免每行预建十多个控件 |
| `UpdateRowUi(ui, g)` | 行 UI、分组 | `void` | 按分组数据刷新卡片文案/配色/展开内容 |
| `MarkPopup_Click(sender, args)` | 菜单 | `void` | 标记选中行为弹窗（label=popup） |
| `MarkNotPopup_Click(sender, args)` | 菜单 | `void` | 标记选中行为非弹窗（label=notpopup） |
| `ExportSamples_Click(sender, args)` | 菜单 | `void` | 导出标注样本为 JSON 并清空标注缓存；没有标注时只提示，不选文件、不清缓存 |
| `AddToBlacklist_Click(sender, args)` | 菜单 | `void` | 将选中行 exe 加入黑名单 |
| `AddToWhitelist_Click(sender, args)` | 菜单 | `void` | 将选中行 exe 加入白名单 |
| `AddRuleFromSelection(whitelist)` | bool | `void` | 内部：从选中日志行提取 exe 并加规则 |

### 匿名命名空间工具函数

| 函数 | 输入 | 输出 | 说明/副作用 |
|---|---|---|---|
| `ReadAllText(path)` | 文件路径 | `std::wstring` | 读整个文件为宽串 |
| `GetFileTime(path)` | 文件路径 | `uint64_t` | 获取文件最后修改时间（FILETIME→uint64） |
| `ReplaceAll(s, from, to)` | 串、from、to | `void` | 全局替换（in-place） |
| `TranslateTokenName(s, en, zh)` | 串、英文、中文 | `void` | 替换启发式得分项名为中文 |
| `TranslateLogLine(raw)` | 原始日志行 | `std::wstring` | 整行翻译为中文显示 |

## 更新日志

| 版本 | 日期 | 变更说明 |
|---|---|---|
| Beta 0.7 | - | 初始版本 |
| Beta 0.8 | 2026-09-26 | 隐私声明页；游戏模式（全屏游戏焦点窃取拦截）；主页改版（引擎状态/并排入口）；日志页排版；规则冲突改为确认框并定位选中、新增规则默认匹配模式改精确；移除黑名单强杀；改为自包含分发 |
