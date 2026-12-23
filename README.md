# PopKiller

> 基于 WinUI 3 (C++/WinRT) 的 Windows 弹窗拦截工具。
> 通过黑白名单规则、共享规则库、启发式特征打分与静态机器学习模型，自动识别并关闭广告及流氓软件弹窗。
>
> 项目主页：[gongyun.ccwu.cc](https://gongyun.ccwu.cc/) ｜ 启发式判断介绍：[gongyun.ccwu.cc/lab](https://gongyun.ccwu.cc/lab)

[![License](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE.txt)
[![Release](https://img.shields.io/github/v/release/lmg325586/PopKiller?include_prereleases)]()
<!-- ALL-CONTRIBUTORS-BADGE:START - Do not remove or modify this section -->
[![All Contributors](https://img.shields.io/badge/all_contributors-2-orange.svg?style=flat-square)](#contributors-)
<!-- ALL-CONTRIBUTORS-BADGE:END -->

---

当前仓库提交快于release最新版

## 目录

- [功能特性](#功能特性)
- [截图](#截图)
- [快速开始](#快速开始)
- [使用说明](#使用说明)
- [规则格式](#规则格式)
- [社区规则库](#社区规则库)
- [配置文件](#配置文件)
- [日志格式](#日志格式)
- [编译指南](#编译指南)
- [项目结构](#项目结构)
- [路线图](#路线图)
- [贡献指南](CONTRIBUTING.md)
- [免责声明](#免责声明)
- [许可证](#许可证)
- [贡献者](#contributors-)
- [部分文档](winui/DOCUMENTATION.md)

---

## 功能特性

| 模块 | 说明 |
| :--- | :--- |
| **规则引擎** | 支持 **进程名 / 完整路径 / 窗口标题 / 窗口类名** 四种匹配字段，并可组合为**多条件 AND**；另支持「**类名随机**」条件 |
| **匹配模式** | 包含（子串）/ 精确（全等）/ 通配符（`*` 与 `?`）；「类名随机」为专用条件类型 |
| **黑白名单** | 黑名单拦截，白名单放行，*白名单优先级最高* |
| **规则编辑** | 选中已有规则可直接修改，无需删除后重加 |
| **规则启用开关** | 规则行首一键启用/停用：停用后仍保留在列表中（置灰显示），但不参与匹配，可随时恢复 |
| **添加规则** | 默认普通模式：按住「拖动选取窗口」拖到目标弹窗松开，自动按「进程 精确」填入；勾选「高级模式」恢复完整条件编辑（多字段/模式、多条件 AND、注释） |
| **规则导入导出** | 一键导出规则为 JSON 文件备份或分享，导入时自动去重合并；可选择是否包含社区规则与墓碑记录 |
| **社区规则库** | 启动时联网拉取仓库 `community_rules.json`，**SHA256 完整性校验**，合并到本地规则，可编辑可删除，删除偏好自动记忆 |
| **墓碑恢复** | 一键恢复所有已移除的社区规则，无需手动编辑 JSON |
| **启发式打分** | 对 20 余项特征（窗口样式、进程路径、数字签名、进程年龄等）加权评分 |
| **机器学习识别** | 可选开关：启发式评分落在 **35–95 灰区**时，由随机森林 + 逻辑回归双 ONNX 模型投票决定是否拦截（27 维特征）；灰区外不参与 |
| **拦截通知** | 拦截到弹窗时在系统右下角弹出 Toast 通知，显示被拦截进程与窗口标题，通知内可一键「查看日志 / 加入白名单」，可在设置中开关 |
| **窗口拾取** | 支持点击选取与按住拖动选取（十字准星跟随；自动跳过工具提示 / 阴影 / 输入法等基础设施窗口）；提取进程 / 路径 / 类名 / 标题，选窗后显示启发式评分与 ML 判定 |
| **游戏模式** | 全屏游戏时，拦截「新建且不在白名单的进程抢夺前台」（阻止置顶并关闭），日志标记为「焦点窃取」；**仅当前台窗口真正铺满屏幕**才视为全屏（启动画面/繁忙态不再误判），且拖影 / 工具提示 / 输入法 / 系统遮罩 / 启动画面 / GameBar / RTSS 等自动跳过；全屏状态每 250ms 刷新，窗口显示事件到达时就地补采样；设置中开关，默认关 |
| **隐私声明** | 设置 → 关于 内置隐私声明页，说明本地存储与联网行为 |
| **主页导航** | 卡片式主页：拦截引擎状态（含当前是否以管理员身份运行）、并排的拦截/设置入口、系统信息卡片 |
| **系统托盘** | 最小化到托盘，右键菜单快速切换拦截状态、跳转页面 |
| **关闭行为** | 关闭窗口时选择：每次询问 / 完全退出 / 最小化到托盘 |
| **日志系统** | 卡片式「历史记录」界面：每条日志显示状态图标、动作、时间、进程与判定依据，展开可查看提示条、详细信息与事件记录；支持搜索、筛选、标注与详细日志模式 |
| **安装包** | 提供机器级中文安装包（Inno Setup）：默认安装到 `C:\PopKiller`，覆盖升级自动保留规则/配置/模型，卸载清理自启项与运行期数据 |

---

## 截图

| 主页（浅色） | 主页（深色） |
| :---: | :---: |
| ![主页 浅色](docs/shot_home_light.png) | ![主页 深色](docs/shot_home_dark.png) |

| 拦截日志（浅色） | 设置（深色） |
| :---: | :---: |
| ![拦截日志 浅色](docs/shot_log_light.png) | ![设置 深色](docs/shot_settings_dark.png) |

> 另有 `docs/shot_log_dark.png`、`docs/shot_settings_light.png`。

---

## 快速开始

### 下载使用

两种方式任选：

1. **安装包（推荐）**：从 [Releases](https://github.com/lmg325586/PopKiller/releases) 下载 `PopKiller-Beta<x.y.z>-x64-setup.exe`，双击安装。
   - 机器级安装（需管理员权限），中文界面，默认目录 `C:\PopKiller`；
   - 安装时可勾选「创建桌面快捷方式」与「开机自动启动」；
   - **覆盖升级**：直接安装更高版本即可，保留规则、配置、标注记录与已有 `StaticML` 模型；
   - **程序更新**：设置页可手动检查并安装新版。程序默认每天检查 GitHub Releases 中的正式版和预发行版。开启「托盘后台自动更新」后，主窗口隐藏到托盘时会下载并安装经校验的新版，Windows 可能要求确认管理员权限。
   - **卸载**：清理 PopKiller 管理的自启项和安装目录中的运行期文件。手动计划任务和用户数据目录中的配置会保留。
2. **便携包**：下载 `.7z` 解压后运行 `winui.exe`，无需安装。

> 当前为 Beta 阶段，仅在 Windows 11 x64 下充分测试；Windows 10 可运行但 UI 可能存在显示问题。
>
> 本仓库只提供 WinUI 3 版。想在 Windows 7 上使用，见 [Windows 7 兼容版 fork 仓库](https://github.com/Mission521/PopKiller)（系统界面 + 托盘气泡通知）。

### 首次使用

1. 运行程序，在「弹窗拦截」页打开总开关；
2. 程序会自动从 GitHub 拉取最新社区规则库（首次启动需联网）；
3. 添加规则默认普通模式：按住「拖动选取窗口」按钮拖到目标弹窗上松开，自动填入精确匹配的进程规则；
4. 选择 **名单类型**（黑名单/白名单）后点击「添加」保存；需要组合多条件或调整字段/模式时勾选「高级模式」；
5. 在「设置」页可开启开机自启、拦截通知、调整启发式模式、启用机器学习识别与详细日志开关。

---

## 使用说明

### 主页导航

程序启动后进入主页，自上而下依次为：

- **拦截引擎**：显示引擎状态（运行中 / 已暂停 / 已关闭）与当前权限（管理员 / 普通用户），关闭时提供「开启拦截」快捷按钮；
- **弹窗拦截 / 应用设置**：两张并排的操作卡，点击分别进入规则管理页与设置页；
- **系统信息**：显示 Windows 版本、版本号、注册用户与组织。

鼠标悬停卡片时显示辉光效果。也可通过左侧导航栏或托盘菜单切换页面。

### 添加规则

进入「弹窗拦截」页面，在「添加规则」卡片操作。默认是面向普通用户的**普通模式**，勾选右上角「高级模式」切换为完整条件编辑（开关状态会记住）：

**普通模式：**

1. 按住「拖动选取窗口」按钮拖到目标弹窗上松开（鼠标跟随十字准星，目标窗口有高亮框；会自动跳过工具提示、阴影、输入法等基础设施窗口，拖到本程序窗口或桌面上无效；右键或 ESC 取消）；
2. 自动按「进程 精确」填入规则，下方显示识别结果；
3. 选择名单类型（黑名单/白名单）后点击「添加」保存。

**高级模式：**

1. 点击「+ 添加条件」可调整字段与匹配模式；点击「选取窗口」，移动鼠标点击目标窗口（右键或 ESC 取消）；
2. 拾取后自动填充进程名、路径、类名、标题，并显示启发式评分与 ML 判定（仅作参考，可修改）；
3. 选择条件：
   - **名单类型**：黑名单（拦截）/ 白名单（放行）
   - **匹配字段**：进程 / 路径 / 标题 / 类名 / 类名随机
   - **匹配模式**：包含 / 精确 / 通配符（「类名随机」无需模式串）
   - 点击「+ 添加条件」可组合**多个条件（最多 4 个）**，全部满足才命中（AND）
4. 可选填写注释，确认后点击「添加」。

> 普通/高级模式切换时会清空未提交的条件，避免隐藏条件被误提交。

> 冲突处理：如果添加的规则与已有相反名单规则内容相同，**不会直接新增**，而是弹出确认框询问是否编辑该冲突规则——选择「编辑该规则」会定位并打开该规则的编辑框（同时重置上方添加栏），选择「取消」则放弃。

### 编辑规则

1. 在规则列表中选中要修改的规则（也可右键或双击该规则）；
2. 弹出「编辑规则」对话框，回填该规则的名单类型与全部条件（可增删条件行）；
3. 修改后点击「保存」完成更新，点击「取消」放弃；
4. 编辑社区规则时，原社区规则会被记入删除偏好（墓碑），修改后的规则保存为本地规则。

### 搜索与管理

- 在规则列表上方的搜索框输入关键词，可实时过滤规则；
- 每条规则行首有**启用开关**：关闭后规则仍保留（文本置灰），但**不参与匹配**；重新打开即恢复。停用状态会写入 `rules.json`（`"enabled": false`）；
- 选中规则后点击「编辑选中」修改规则，点击「删除选中」移除该规则；
- 删除社区规则后，该规则的键会被记入 `communityRemoved`，下次拉取时自动跳过；
- 所有规则（包括社区规则）自动保存到数据目录的 `rules.json`。

### 日志页（拦截日志）

「拦截日志」页采用卡片式「历史记录」布局：

- 页头右侧为**筛选器**下拉（全部 / 仅拦截 / 仅放行 / 仅监控 / 命中黑白名单 / ML 与启发冲突 / ML 与名单冲突），下方为搜索框与刷新、清空、导出训练数据按钮；
- **每条记录一张卡片**：左侧状态图标（拦截=盾牌 / 放行=对勾 / 监控=眼睛），中间为动作与时间（含日期）、进程名，右侧为判定依据（黑名单 / 白名单 / 启发式 / 焦点窃取）与展开箭头；
- **展开后**显示：提示条（如「命中黑名单规则，已关闭该窗口」）、`详细信息`（进程 / 窗口标题 / 窗口类名 / 判定依据 / 启发式分数 / ML 判定 / 时间范围）、操作提示、「打开规则页」链接，以及最近 100 条原始事件记录；
- 同一窗口的重复拦截会聚合为一条，显示「共 N 次」与时间范围；
- 卡片上**右键**可标注为弹窗/误关、加入黑名单/白名单。

### 恢复已移除的社区规则

如果之前删除过社区规则（规则被记入墓碑），规则页面会出现「恢复已移除规则」按钮：

1. 点击「恢复已移除规则」按钮；
2. 程序清空墓碑记录并重新拉取社区规则，所有被移除的规则恢复显示；
3. 没有墓碑记录时按钮自动隐藏。

### 导入导出规则

点击规则列表标题右侧的「导入导出」按钮，进入导入导出页面。

**导出规则：**

1. 选择是否「包含社区规则」（默认勾选）；
2. 选择是否「包含已禁用的社区规则（墓碑记录）」（默认勾选）；
3. 点击「选择保存位置…」，选择 JSON 文件保存路径；
4. 导出完成后显示导出的规则条数与墓碑记录条数。

**导入规则：**

1. 点击「选择规则文件…」，选择之前导出的 JSON 文件；
2. 程序会自动解析并与现有规则合并，重复规则自动跳过；
3. 导入的规则统一保存为本地规则（`fromCommunity=false`）；
4. 导入完成后显示新增条数与跳过重复条数。

> 导出的 JSON 文件可用于备份、多设备同步或分享给他人。导入时不会覆盖现有规则，仅合并新增项。

### 社区规则库

- 程序启动时自动从 GitHub 拉取最新 `community_rules.json`；
- 拉取的社区规则合并到本地规则列表中，**可编辑、可删除**；
- 删除社区规则后，该规则的键会被记入 `communityRemoved` 列表，下次拉取时自动跳过；
- 点击「恢复已移除规则」可一键恢复所有被删除的社区规则；
- 离线启动时使用上次缓存的规则；
- 拉取失败时状态文本显示错误信息并出现「重试」按钮。

### 启发式与机器学习

启发式判断原理与特征介绍见 [gongyun.ccwu.cc/lab](https://gongyun.ccwu.cc/lab)（项目主页：[gongyun.ccwu.cc](https://gongyun.ccwu.cc/)）。

在「设置」页面可切换启发式引擎工作模式与机器学习识别开关：

**启发式模式：**

| 模式 | 说明 |
| :--- | :--- |
| **关闭** | 仅按黑白名单规则拦截，不进行启发式评估 |
| **仅记录** | 对所有窗口打分并写入日志，但不自动拦截（用于调参和观察） |
| **自动拦截** | 分数达到阈值（默认 70）的窗口自动关闭 |

**静态机器学习识别：**

- 内置两个 ONNX 模型：**随机森林**（`popup_rf.onnx`）与**逻辑回归**（`popup_lr.onnx`）；
- 基于 27 维特征联合预测：21 项窗口二值特征（含用户空闲>5秒 / 窗口离鼠标>300px / 父进程类别 / 是否与刚在前台进程同进程）+ 标题长度 + 广告关键词命中数 + 白名单进程标记 + Chromium 类名标记 + 对话框类名标记 + exe 数字占比；
- 两个模型**同时预测为弹窗**时才判定为弹窗（双模型投票，降低误报）；
- **参与仲裁（可选开关）**：启发式评分 `< 35` 直接放行、`> 95` 直接拦截，**35–95 灰区**才调用 ML 投票决定是否拦截；未启用 ML 时灰区回退到阈值判断（默认 70）；
- 仅在启发式模式为「自动拦截」时才会真正拦截；「仅记录」模式只写日志；
- 日志明细：灰区内启用 ML 时写 `ml=Y` / `ml=N`；启用但不在灰区写 `ml=-`；未启用则不写该字段；
- 启用后首次评估时自动加载模型，模型文件位于数据目录的 `StaticML\` 下（受保护安装为 `%LOCALAPPDATA%\PopKiller\data\StaticML\`，首次运行时从程序目录复制）；在线更新与手动替换都改这里，升级不覆盖。

> 机器学习模型基于社区贡献的标注样本训练，仍在持续优化中。欢迎贡献标注数据帮助提升准确率（见 [CONTRIBUTING.md](CONTRIBUTING.md)）。

### 拦截通知

在「设置」页面开启「拦截通知」（默认开启）：

- 拦截到弹窗时，系统右下角弹出 Toast 通知；
- 通知显示被拦截的进程名与窗口标题；
- 通知内的「查看日志 / 加入白名单」按钮可直接操作（打开日志页 / 将该进程加入白名单）；
- 通知不影响程序正常运行，可随时在设置中关闭；
- 关闭后仅写入日志，不再弹出系统通知。

### 开机自启

在「设置 → 开机自启」选择「关闭」「普通自启」或「管理员自启」。普通自启使用当前用户的注册表启动项。管理员自启需要当前账户授权，由 Windows 任务计划程序在登录后以管理员权限启动托盘程序。手动创建的计划任务由用户在 Windows 任务计划程序中管理，仍可使用 `winui.exe --autostart`。管理员自启要求程序装在安装器保护的目录中。

360 安全卫士可能拦截创建管理员自启任务，已在 Win10 上观察到注册返回 `0x80004005`。遇到该错误时，可查阅同一时间的防护拦截记录。创建失败时程序保留原自启设置。

覆盖升级保留自启设置和手动任务。受保护的安装将程序文件放在原安装目录下的 `Program`，规则、设置、标注和日志首次运行时复制到 `%LOCALAPPDATA%\PopKiller\data`。已有目标文件和旧目录中的原始数据均会保留。便携版的文件仍与程序放在一起。

### 关闭行为

在「设置」页面可配置关闭主窗口时的行为：

| 选项 | 说明 |
| :--- | :--- |
| **每次询问** | 关闭窗口时弹出对话框，让用户选择本次是退出还是最小化到托盘（可勾选"记住选择"） |
| **完全退出** | 关闭窗口即退出程序，拦截引擎停止工作 |
| **最小化到托盘** | 关闭窗口仅隐藏到系统托盘，拦截引擎继续后台运行 |

### 单实例运行

- 程序仅允许同时运行一个实例；
- 重复启动时自动激活已有窗口并前置显示；
- 如窗口最小化到托盘，会自动恢复并闪烁提示。

### 系统托盘

- 点击窗口最小化按钮，程序自动隐藏到系统托盘；
- 左键单击托盘图标恢复主窗口；
- 右键单击托盘图标弹出菜单，可快速切换拦截状态、跳转页面或退出程序；
- 右键菜单随 Windows 深/浅色模式自动切换（`AppTheme.h` 内 `DarkMode`）。

---

## 规则格式

规则以 JSON 格式保存在数据目录的 `rules.json` 中：

```json
{
    "version": 1,
    "rules": [
        {
            "list": "B",
            "field": "exe",
            "mode": "contains",
            "pattern": "flashcenter.exe"
        },
        {
            "list": "W",
            "field": "exe",
            "mode": "contains",
            "pattern": "explorer.exe"
        },
        {
            "list": "B",
            "conditions": [
                { "field": "exe",   "mode": "exact",    "pattern": "adpopup.exe" },
                { "field": "title", "mode": "contains", "pattern": "广告" },
                { "field": "class", "mode": "random" }
            ]
        }
    ],
    "communityRemoved": []
}
```

> 单条件规则写平铺的 `field`/`mode`/`pattern`；**多条件规则**写 `conditions` 数组（全部满足才命中，AND，条件顺序无关）。

| 字段 | 取值 | 说明 |
| :--- | :--- | :--- |
| `list` | `B` / `W` | 黑名单 / 白名单 |
| `field` | `exe` / `path` / `title` / `class` | 进程名 / 完整路径 / 窗口标题 / 窗口类名 |
| `mode` | `contains` / `exact` / `wildcard` / `random` | 包含 / 精确匹配 / 通配符 / 类名随机（`random` 时忽略 `pattern`） |
| `pattern` | 字符串 | 匹配内容（不区分大小写）；`mode=random` 时省略 |
| `conditions` | 条件数组 | 多条件 AND；每项含 `field`/`mode`/`pattern` |
| `source` | `community`（可选） | 标记该规则来自社区规则库 |
| `enabled` | `true` / `false`（可选） | 是否启用；缺省视为启用，`false` 时规则保留但不参与匹配 |
| `communityRemoved` | 字符串数组 | 用户删除过的社区规则键列表，下次拉取自动跳过 |

**通配符说明：**

- `*` 匹配任意长度的任意字符（包括空字符）
- `?` 匹配单个任意字符
- 匹配不区分大小写

---

## 社区规则库

### 工作原理

1. 程序启动时，从 GitHub 仓库根目录拉取 `community_rules.json`；
2. 同时拉取 `community_rules_sha256` 校验文件，对规则文件做 SHA256 完整性校验；
3. 校验通过后，社区规则合并到本地 `rules.json` 中，标记 `source: "community"`；
4. 合并时自动去重，已存在的相同规则不会重复添加；
5. 用户删除社区规则后，规则键记入 `communityRemoved`，下次拉取时自动跳过该规则；
6. 点击「恢复已移除规则」可清空墓碑并重新拉取所有社区规则；
7. 离线启动时使用本地已缓存的规则。

### community_rules.json 格式

与本地 `rules.json` 格式一致：

```json
{
    "version": 1,
    "rules": [
        { "list": "B", "field": "exe",   "mode": "contains", "pattern": "flashcenter.exe" },
        { "list": "B", "field": "title", "mode": "contains", "pattern": "热点" },
        { "list": "W", "field": "exe",   "mode": "contains", "pattern": "wechat.exe" }
    ]
}
```

### 贡献

欢迎提交 PR 维护 `community_rules.json`：

1. Fork 本仓库；
2. 编辑根目录下的 `community_rules.json`，按格式添加规则；
3. 提交 PR，描述规则对应的弹窗来源和验证情况；
4. 审核通过后合并，所有用户下次启动即可自动获取新规则。

> 注意：请勿提交针对正常软件的误杀规则。部分系统进程已内置白名单保护。

`community_rules_sha256` 由 CI 维护：推送改动 `community_rules.json` 后，工作流会自动算出新校验值并提交；PR 只校验不写回，不一致时在日志里给出期望值。本地想离线复核可用 `community_rules_sha256_updata.bat`（或 `scripts/Update-CommunitySha.ps1 -Check`），不必手动改这个文件。

---

## 配置文件

数据目录中的 `winui.ini` 保存所有配置：

| Section | Key | 默认值 | 说明 |
| :--- | :--- | :--- | :--- |
| Blocker | Enabled | 0 | 拦截总开关（0=关，1=开） |
| Blocker | CommunityRulesEnabled | 1 | 社区规则库开关（0=关，1=开） |
| Blocker | ForceBlock | 0 | 强制拦截（忽略弹窗形态判断，命中黑名单即关） |
| Blocker | HeuristicMode | 0 | 启发式模式（0=关闭，1=仅记录，2=自动拦截） |
| Blocker | HeuristicThreshold | 70 | 启发式拦截分数阈值 |
| Blocker | MLHeuristic | 0 | 静态机器学习识别（0=关，1=开；启发式灰区 35–95 由双模型仲裁） |
| Blocker | VerboseLog | 0 | 详细日志（0=仅记录拦截，1=记录所有窗口） |
| Blocker | ToastNotify | 1 | 拦截通知（0=关，1=开） |
| Blocker | GameMode | 0 | 游戏模式：全屏游戏时拦截焦点窃取（0=关，1=开） |
| Blocker | AddRuleAdvanced | 0 | 添加规则高级模式（0=普通拖动选取，1=完整条件编辑） |
| UI | Material | 0 | 界面材质（0=普通，1=Mica） |
| UI | CloseBehavior | -1 | 关闭行为（-1=每次询问，1=完全退出，2=最小化到托盘） |

本地规则保存在同目录的 `rules.json`，拦截日志保存在 `blocklog.txt`，标注数据保存在 `labels.json`。

---

## 日志格式

拦截日志保存在程序同目录的 `blocklog.txt`，UTF-8 编码（带 BOM）

**示例：**

```text
2026-08-21 14:30:15 action=block | ev=SHOW | reason=heuristic(75) | owner+15 toolwin+12 topmost+20 notresizable+12 nominmax+12 small+28 notitle+20 young+5 unsigned+12 idle+5 nearmouse+8 raw=FTTFFFFTFTFFTFFTFF ml=Y | title= | class=WindowsForms10.Window.8.app.0.1234567 | exe=adpopup.exe
2026-08-21 14:30:20 action=allow | ev=FG | reason=whitelist | title=文件资源管理器 | class=CabinetWClass | exe=explorer.exe
```

| 字段 | 说明 |
| :--- | :--- |
| 时间戳 | `YYYY-MM-DD HH:MM:SS` 格式的本地时间 |
| `action` | `block`（拦截）/ `monitor`（观察）/ `allow`（白名单放行） |
| `ev` | 触发事件：`SHOW`（窗口显示）/ `FG`（切换到前台） |
| `reason` | `blacklist` / `whitelist` / `community` / `heuristic(分数)` / `heuristic_off`（启发式关闭）/ `focus_steal`（全屏游戏时新建进程抢夺前台） |
| 明细 | 启发式各项得分，如 `toolwin+12`、`signed-5`（仅启发式命中时出现） |
| `raw` | 21 位窗口二值特征串（T/F），启用启发式时输出 |
| `ml` | 机器学习预测结果：`Y`=弹窗 / `N`=非弹窗 / `-`=跳过（ML 未启用或未参与） |
| `title` | 窗口标题（小写） |
| `class` | 窗口类名（小写） |
| `exe` | 进程名（小写） |

在「拦截日志」页面可查看卡片式日志：支持搜索、筛选、手动刷新、清空，展开卡片可看判定依据与原始事件。日志文件超过 1 MiB 时自动截断。

---

## 编译指南

### 编译环境

| 项目 | 要求 |
| :--- | :--- |
| IDE | Visual Studio 2022 |
| 工作负载 | 使用 C++ 的桌面开发 |
| SDK | Windows App SDK 2.4（NuGet 还原） |
| 语言标准 | C++17 及以上 |
| 系统 | Windows 10 1809+ / Windows 11 |
| PowerShell | **PowerShell 7（pwsh）** — 构建/打包脚本会强制检查版本，PS 5.1 会直接报错退出 |

### 第三方依赖

完整清单、版本与许可全文见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) 与 `third_party/licenses/`。主要组件：

- [nlohmann/json](https://github.com/nlohmann/json) 3.12.0 — JSON 解析（MIT，单头文件 `winui/vendor/json.hpp`）
- [Microsoft.ML.OnnxRuntime](https://www.nuget.org/packages/Microsoft.ML.OnnxRuntime) 1.29.0 — ONNX 模型推理引擎（MIT，NuGet 自动还原）
- Windows App SDK 2.4.0 与 Windows ML 运行时 2.2.12 — WinUI 3 框架与 AI/ML 组件（Microsoft 软件许可条款，NuGet 自动还原）
- Microsoft Edge WebView2 SDK 1.0.4129.50 — WebView2 加载器（BSD 2-Clause）
- [Crashpad](https://crashpad.chromium.org/) v0.3.0 — Chromium 崩溃处理组件（Apache License 2.0），以预编译包 `third_party/Crashpad_Windows_x64_v0.3.0`（`client.lib` + `crashpad_handler.exe`）接入
- C++/WinRT、Windows Implementation Library、Windows SDK 构建工具、Inno Setup — 仅构建期使用

### 编译步骤

```bash
# 克隆仓库
git clone https://github.com/lmg325586/PopKiller.git
cd PopKiller
```

1. 双击 `winui.slnx` 打开解决方案；
2. 选择 `x64 / Release` 配置；
3. 生成解决方案（首次生成会自动还原 NuGet 包，包括 Windows App SDK 与 ONNX Runtime）；Crashpad 预编译包已随仓库提供在 `third_party\Crashpad_Windows_x64_v0.3.0`，无需另外下载（想改用仓库外的副本时用 `msbuild /p:CrashpadRoot=<路径>` 指定），构建后会把 `crashpad_handler.exe` 复制到输出目录；
4. 预构建事件会自动运行 `scripts/GenerateVersion.ps1`，根据 git 提交哈希与日期生成 `VersionInfo.h`；
5. 输出目录下的 `winui.exe` 即为可执行文件；
6. 确保 `StaticML\` 目录下的两个 `.onnx` 模型文件与 `winui.exe` 在同一目录层级；
7. （可选）生成安装包：安装 [Inno Setup 6.5+ / 7.x](https://jrsoftware.org/isdl.php)（中文语言文件已随仓库提供），再执行
   `pwsh -File installer\New-Setup.ps1 -Version x.y.z`，产物输出到 `dist\`。

> 说明：本项目为**自包含（self-contained）**部署，Release 包内已含 Windows App SDK 运行时，**目标机无需单独安装**；建议目标机具备 VC++ 2015–2022 x64 运行库。
> 构建时 `winui.vcxproj` 会从本机已安装的 WinAppSDK 框架包复制 `Microsoft.WindowsAppRuntime.Insights.Resource.dll` 到输出目录（`AppNotificationManager.Register()` 需要该文件，见 WindowsAppSDK #6774）；请确保**构建机**已安装对应的 WinAppSDK Runtime。

---

## 项目结构

```
PopKiller/
├── community_rules.json          # 社区共享规则库
├── community_rules_sha256       # 社区规则 SHA256 校验文件
├── community_rules_sha256_updata.bat  # 一键更新 SHA256 脚本
├── README.md                     # 项目说明
├── LICENSE.txt                   # MIT 许可证
├── THIRD_PARTY_NOTICES.md        # 第三方组件许可声明与文本索引
├── winui.slnx                    # Visual Studio 解决方案
├── .gitattributes                # Git 属性（规则文件标记为 binary，防止换行符转换）
├── docs/                         # 文档与截图
├── third_party/                  # 随仓库提供的预编译依赖（Crashpad 与各组件许可全文）
├── scripts/                      # 构建脚本
│   ├── GenerateVersion.ps1      # 预构建版本号生成（日期 + git 哈希）
│   └── Update-CommunitySha.ps1   # 更新 community_rules_sha256 的 PowerShell 脚本
├── StaticML/                     # 机器学习模型文件
│   ├── popup_rf.onnx              # 随机森林模型
│   └── popup_lr.onnx              # 逻辑回归模型
├── ML/                           # 模型训练脚本
│   ├── train.py                   # 训练主脚本（5折交叉验证 + 多模型对比 + ONNX导出）
│   ├── start.bat                  # 训练启动脚本
│   └── cache/                     # 样本缓存与去重
│       ├── dedup.py               # 样本去重脚本
│       └── start.bat
├── installer/                     # 安装包（Inno Setup）
│   ├── PopKiller.iss              # Inno Setup 脚本（机器级 / 中文界面 / 升级保留数据）
│   ├── New-Setup.ps1              # 生成安装包（暂存文件 + 补 VC++ 运行时 + 调 ISCC）
│   ├── lang/ChineseSimplified.isl # 简体中文语言文件
│   ├── New-Msi.ps1                # 旧 WiX MSI 脚本（已弃用，保留参考）
│   └── CleanupCA/                 # 旧 MSI 的卸载清理 CustomAction（已弃用）
└── winui/                         # 主项目
    ├── App.xaml(.cpp/.h)          # 应用入口（含单实例逻辑）
    ├── MainWindow.xaml(.cpp/.h)   # 主窗口（导航框架、托盘、最小尺寸、关闭行为）
    ├── HomePage.xaml(.cpp/.h)     # 主页（引擎状态、导航卡片、系统信息、辉光效果）
    ├── PopupBlockerPage.xaml(.cpp/.h) # 拦截规则页
    ├── RuleIOPage.xaml(.cpp/.h/.idl)  # 规则导入导出页
    ├── SettingsPage.xaml(.cpp/.h)     # 设置页（外观、拦截、通知、自启、关闭行为、关于）
    ├── BlockLogPage.xaml(.cpp/.h)     # 拦截日志页（卡片式历史记录、筛选/搜索、展开详情）
    ├── LicensePage.xaml(.cpp/.h/.idl) # 许可证页
    ├── PrivacyPage.xaml(.cpp/.h/.idl) # 隐私声明页
    ├── PopupBlocker.h              # 拦截引擎核心（钩子、匹配、日志、社区规则拉取、SHA256校验、通知回调、焦点窃取）
    ├── HeuristicScorer.h           # 启发式打分引擎
    ├── HeuristicML.h               # 静态机器学习识别（ONNX 双模型推理）
    ├── RuleTypes.h                 # 规则类型定义与工具函数
    ├── RuleStorage.h               # 规则 JSON 读写存储与序列化
    ├── LabelStorage.h              # 日志标注数据存储与训练样本导出
    ├── FilePicker.h                # 公共文件选择器
    ├── AutoStart.h                 # 开机自启动管理
    ├── WindowPicker.h              # 窗口拾取器
    ├── TrayIcon.h                  # 系统托盘
    ├── CrashpadReport.h            # 崩溃转储（Crashpad 接入）与全局异常处理
    ├── AppSettings.h               # 配置读写（ini）
    ├── AppTheme.h                  # 主题与标题栏（含原生菜单深色模式）
    ├── VersionInfo.h               # 自动生成的版本号（预构建脚本生成）
    ├── winui.rc                    # 版本资源文件
    ├── vendor/json.hpp             # nlohmann/json 库
    └── Assets/
```

---

## 路线图

- [x] 黑白名单规则引擎
- [x] 通配符与路径匹配
- [x] 窗口拾取工具
- [x] 启发式特征打分
- [x] 数字签名校验
- [x] 详细日志开关
- [x] 系统托盘支持
- [x] 规则存储 JSON 化
- [x] 社区规则库联网拉取与合并
- [x] 社区规则可编辑、删除偏好记忆
- [x] 开机自启
- [x] 单实例运行
- [x] 规则编辑
- [x] 规则导入/导出
- [x] 日志大小限制与轮转
- [x] 日志标注与训练样本导出
- [x] 静态机器学习识别（灰区仲裁，可在设置中开关）
- [x] 拦截通知（Toast）
- [x] 主页卡片导航
- [x] 预构建版本标记
- [x] 社区规则 SHA256 完整性校验
- [x] 墓碑恢复（一键恢复已移除的社区规则）
- [x] 关闭行为选择（询问/退出/最小化到托盘）
- [x] 隐私声明页
- [x] 游戏模式（全屏游戏焦点窃取拦截）
- [x] 主页引擎状态与快捷开启
- [x] 规则逐条启用/停用开关
- [x] 卡片式日志页（展开详情 + 事件记录）
- [x] 焦点窃取分支的基础设施窗口硬过滤（拖影/提示/IME/系统遮罩/启动画面/GameBar/RTSS）
- [x] 全屏判定要求前台窗口铺满屏幕（消除启动画面误判）
- [x] 机器级中文安装包（Inno Setup，覆盖升级保留规则/配置/模型）
- [x] 界面规范对齐（卡片底色/圆角/间距与 WinUI 3 一致）
- [x] 添加规则普通/高级模式与拖动选取窗口
- [x] 窗口拾取改用低级钩子（跟随十字准星、跳过基础设施窗口、不再触发全屏/勿扰切换）
- [x] 焦点窃取判定提速（250ms 全屏轮询 + SHOW 就地补采样）
- [ ] 等你来提出

---

## 贡献

规则提交、训练样本与问题反馈请见 [CONTRIBUTING.md](CONTRIBUTING.md)。

---

## 免责声明

> 本工具仅供学习与研究使用。
>
> 启发式打分基于经验权重，机器学习模型基于有限样本训练，均存在误判可能；社区规则由用户贡献，未经逐一验证。
>
> 使用本工具造成的任何直接或间接损失，作者不承担责任。
>
> 如遇正常软件被误拦截，请添加白名单规则，或提交 Issue / PR 帮助改进。

---

## 许可证

[MIT License](LICENSE.txt)

第三方组件（nlohmann/json、Crashpad、ONNX Runtime、Windows App SDK、Windows ML、WebView2、MSVC 运行时等）的许可声明与全文见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) 与 `third_party/licenses/`；安装包会把这两份内容装到程序目录。

## Contributors ✨

感谢这些了不起的人:

<!-- ALL-CONTRIBUTORS-LIST:START - Do not remove or modify this section -->
<!-- prettier-ignore-start -->
<!-- markdownlint-disable -->
<table>
  <tbody>
    <tr>
      <td align="center" valign="top" width="14.28%"><a href="http://knightdf.cn"><img src="https://avatars.githubusercontent.com/u/97825853?v=4?s=100" width="100px;" alt="Knight Fang"/><br /><sub><b>Knight Fang</b></sub></a><br /><a href="https://github.com/lmg325586/PopKiller/commits?author=knight-de-ficus" title="Code">💻</a></td>
      <td align="center" valign="top" width="14.28%"><a href="https://github.com/Mission521"><img src="https://avatars.githubusercontent.com/u/64177832?v=4?s=100" width="100px;" alt="Mission521"/><br /><sub><b>Mission521</b></sub></a><br /><a href="https://github.com/lmg325586/PopKiller/commits?author=Mission521" title="Code">💻</a></td>
    </tr>
  </tbody>
</table>

<!-- markdownlint-restore -->
<!-- prettier-ignore-end -->

<!-- ALL-CONTRIBUTORS-LIST:END -->

This project follows the [all-contributors](https://github.com/all-contributors/all-contributors) specification. Contributions of any kind welcome!
