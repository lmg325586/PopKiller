# 第三方组件许可声明

PopKiller 本身以 [MIT License](LICENSE.txt) 发布。本文件列出项目使用、链接或随安装包分发的全部第三方组件及其许可。

## 随程序分发

| 组件 | 版本 | 许可证 | 用途 | 许可文本 |
|---|---|---|---|---|
| [nlohmann/json](https://github.com/nlohmann/json) | 3.12.0 | MIT | JSON 解析（单头文件 `winui/vendor/json.hpp`，编译进可执行文件） | [NlohmannJson-LICENSE.txt](third_party/licenses/NlohmannJson-LICENSE.txt) |
| [Crashpad](https://crashpad.chromium.org/) | v0.3.0 | Apache License 2.0 | 崩溃转储：`client.lib` 静态链接，`crashpad_handler.exe` 随包分发 | [Crashpad-LICENSE.txt](third_party/licenses/Crashpad-LICENSE.txt) |
| [ONNX Runtime](https://github.com/microsoft/onnxruntime) | 1.29.0 | MIT | 弹窗分类模型的本地推理（`onnxruntime.dll`） | [ONNX-Runtime-LICENSE.txt](third_party/licenses/ONNX-Runtime-LICENSE.txt)、[第三方声明](third_party/licenses/ONNX-Runtime-ThirdPartyNotices.txt) |
| [Windows App SDK](https://github.com/microsoft/WindowsAppSDK)（含 WinUI、AI、ML、Widgets 等子包） | 2.4.0 | Microsoft 软件许可条款 | UI 框架与自包含运行时 | [WindowsAppSDK-license.txt](third_party/licenses/WindowsAppSDK-license.txt)、[第三方声明](third_party/licenses/WindowsAppSDK-NOTICE.txt) |
| Windows ML 运行时（含 DirectML） | 2.2.12 | Microsoft 软件许可条款 | AI/ML 组件与推理后端 | [WindowsML-license.txt](third_party/licenses/WindowsML-license.txt)、[第三方声明](third_party/licenses/WindowsML-ThirdPartyNotices.txt) |
| [Microsoft Edge WebView2 SDK](https://developer.microsoft.com/microsoft-edge/webview2/) | 1.0.4129.50 | BSD 2-Clause | Windows App SDK 使用的 WebView2 加载器 | [WebView2-LICENSE.txt](third_party/licenses/WebView2-LICENSE.txt)、[声明](third_party/licenses/WebView2-NOTICE.txt) |
| Microsoft Visual C++ 运行时 | 14.x | Microsoft 可再发行组件条款 | 目标机运行库（app-local 分发） | 随 Visual Studio 安装，见[微软文档](https://learn.microsoft.com/cpp/windows/redistributing-visual-cpp-files) |

## 仅构建期使用（不随安装包分发）

| 组件 | 版本 | 许可证 | 许可文本 |
|---|---|---|---|
| [C++/WinRT](https://github.com/microsoft/cppwinrt) | 3.0.260818.1 | MIT | [CppWinRT-LICENSE.txt](third_party/licenses/CppWinRT-LICENSE.txt) |
| [Windows Implementation Library](https://github.com/microsoft/wil) | 1.0.260126.7 | MIT | [WIL-LICENSE.txt](third_party/licenses/WIL-LICENSE.txt) |
| Windows SDK 构建工具 / MSIX 打包工具 | 10.0.28000.2705 / 1.7.260610101 | Microsoft 许可条款 | [第三方声明](third_party/licenses/WindowsSDK-BuildTools-NOTICE.txt) |
| [Inno Setup](https://jrsoftware.org/isinfo.php) | 6.5+ / 7.x | Inno Setup License | 见 [Inno Setup 许可](https://jrsoftware.org/files/is/license.txt) |

## 说明

- 上表“许可文本”列的文件完整收录在 `third_party/licenses/`；安装包会把本文件与 `licenses\` 目录一并安装到程序目录。
- Windows 系统组件（DirectWrite、DWriteCore 等）随 Windows App SDK 分发，授权沿用 Windows 系统许可。
- 本项目未修改上述任何第三方组件的源码；Crashpad 以预编译库与可执行文件形式接入，nlohmann/json 以未修改的单头文件形式包含。
