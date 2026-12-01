#include "pch.h"
#include "LicensePage.xaml.h"
#if __has_include("LicensePage.g.cpp")
#include "LicensePage.g.cpp"
#endif

using namespace winrt;
using namespace Microsoft::UI::Xaml;

namespace winrt::winui::implementation
{
    LicensePage::LicensePage()
    {
        InitializeComponent();

        LicenseText().Text(LR"(
The MIT License (MIT)
Copyright © 2026 lmg325586
Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the “Software”), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED “AS IS”, WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.)

第三方组件
- nlohmann/json 3.12.0（MIT）：JSON 解析
- Crashpad v0.3.0（Apache License 2.0）：崩溃转储
- ONNX Runtime 1.29.0（MIT）：模型推理
- Windows App SDK 2.4.0 / Windows ML 2.2.12（Microsoft 软件许可条款）：UI 框架与 AI 组件
- Microsoft Edge WebView2 SDK（BSD 2-Clause）：WebView2 加载器
- Microsoft Visual C++ 运行时（Microsoft 可再发行组件条款）
完整许可文本见程序目录下的 THIRD_PARTY_NOTICES.md 与 licenses 目录。)");
    }

    void LicensePage::BackButton_Click(IInspectable const&, RoutedEventArgs const&)
    {
        if (Frame().CanGoBack())
        {
            Frame().GoBack();
        }
    }
}