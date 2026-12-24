#include "pch.h"
#include "PopupBlockerPage.xaml.h"
#include "AppSettings.h"
#include "WindowPicker.h"
#include "App.xaml.h"
#include "RuleIOPage.xaml.h"
#include <microsoft.ui.xaml.window.h>
#include <winrt/Microsoft.UI.Input.h>
#include <algorithm>
#if __has_include("PopupBlockerPage.g.cpp")
#include "PopupBlockerPage.g.cpp"
#endif

using namespace winrt;
using namespace Microsoft::UI::Xaml;

namespace
{
    // 单条规则最多允许的条件数
    inline constexpr size_t kMaxConditions = 4;

    // “类名随机”字段在字段组合框中的索引（与 FieldLabel 的 case 对应）
    inline constexpr int kRandomClassField = 4;

    // 状态刷新定时器间隔（毫秒）
    inline constexpr int kStatusTimerMs = 500;

    // 条件面板滚动区最大高度（逻辑像素）
    inline constexpr double kCondPanelMaxHeight = 360.0;

    // 条件行组合框宽度（逻辑像素）
    inline constexpr double kFieldComboWidth = 96.0;
    inline constexpr double kModeComboWidth = 80.0;
    inline constexpr double kListTypeComboWidth = 90.0;

    // 次要文本颜色（ARGB）
    inline constexpr winrt::Windows::UI::Color kTextDimColor{ 0xFF, 0x80, 0x80, 0x80 };
    // 警告文本颜色（ARGB）
    inline constexpr winrt::Windows::UI::Color kWarnColor{ 0xFF, 0xE6, 0xA2, 0x3C };

    // 无效索引哨兵
    inline constexpr size_t kInvalidIndex = static_cast<size_t>(-1);

    // ContentDialog 首次 ShowAsync 可能缺入场动画（WinUI 已知问题 microsoft/microsoft-ui-xaml#8476）：
    // ShowAsync 前显式指定默认样式，使模板在进入弹窗树前即定型。
    void ApplyDefaultDialogStyle(winrt::Microsoft::UI::Xaml::Controls::ContentDialog const& d)
    {
        if (auto res = winrt::Microsoft::UI::Xaml::Application::Current().Resources().TryLookup(winrt::box_value(L"DefaultContentDialogStyle")))
            if (auto style = res.try_as<winrt::Microsoft::UI::Xaml::Style>()) d.Style(style);
    }

    const wchar_t* ListTypeKey(int idx) { return idx == 1 ? L"W" : L"B"; }
    const wchar_t* ListTypeLabel(int idx) { return idx == 1 ? L"白名单" : L"黑名单"; }

    const wchar_t* FieldLabel(int idx)
    {
        switch (idx) {
        case 0:  return L"进程";
        case 1:  return L"路径";
        case 2:  return L"标题";
        case kRandomClassField:  return L"类名随机";
        default: return L"类名";
        }
    }

    const wchar_t* MatchModeLabel(int idx)
    {
        switch (idx) {
        case 0:  return L"包含";
        case 1:  return L"精确";
        default: return L"通配符";
        }
    }
}

namespace winrt::winui::implementation
{
    std::wstring PopupBlockerPage::PendingSearch;

    PopupBlockerPage::~PopupBlockerPage()
    {
        if (m_statusTimer) m_statusTimer.Stop();
        if (m_searchTimer) m_searchTimer.Stop();
        // 加锁清空回调，防止引擎后台线程在页面析构瞬间调用
        std::lock_guard lock(PopupBlocker::CallbackMutex);
        PopupBlocker::EnabledChangedCallback = nullptr;
        PopupBlocker::CommunityRulesFetchCallback = nullptr;
    }

    PopupBlockerPage::PopupBlockerPage()
    {
        InitializeComponent();

        this->NavigationCacheMode(Navigation::NavigationCacheMode::Disabled);

        AddConditionRow(false, ConditionItem{});

        // 添加规则模式：默认普通（拖动选取），勾选「高级模式」恢复完整条件编辑
        m_advancedAdd = AppSettings::ReadInt(L"Blocker", L"AddRuleAdvanced", 0) == 1;
        AdvancedModeCheck().IsChecked(box_value(m_advancedAdd)
            .try_as<winrt::Windows::Foundation::IReference<bool>>());
        ApplyAddRuleMode();

        m_statusTimer = DispatcherTimer();
        m_statusTimer.Interval(std::chrono::milliseconds{ kStatusTimerMs });
        m_statusTimer.Tick({ get_weak(), &PopupBlockerPage::StatusTimer_Tick });
        m_statusTimer.Start();

        // 搜索防抖：输入停顿 200ms 后才重建列表，避免每敲一键重建所有行
        m_searchTimer = DispatcherTimer();
        m_searchTimer.Interval(std::chrono::milliseconds{ 200 });
        m_searchTimer.Tick({ get_weak(), &PopupBlockerPage::SearchTimer_Tick });
        m_resumeButton = winrt::Microsoft::UI::Xaml::Controls::Button();
        m_resumeButton.Content(winrt::box_value(L"立即恢复"));
        m_resumeButton.Click({ get_weak(), &PopupBlockerPage::ResumeButton_Click });

        PopupBlocker::EnsureDefaultRules();

        EnableToggle().IsOn(AppSettings::ReadInt(L"Blocker", L"Enabled", 0) == 1);

        // 外层与内层 Lambda 全部捕获弱引用
        auto setupCallbacks = [weakThis = get_weak()]()
            {
                if (auto self = weakThis.get())
                {
                    PopupBlocker::EnabledChangedCallback = [weakThis]()
                        {
                            if (auto s = weakThis.get()) {
                                s->m_initialized = false;
                                s->EnableToggle().IsOn(AppSettings::ReadInt(L"Blocker", L"Enabled", 0) == 1);
                                s->m_initialized = true;
                            }
                        };

                    PopupBlocker::CommunityRulesFetchCallback = [weakThis](bool ok, std::wstring msg)
                        {
                            if (auto s = weakThis.get()) {
                                s->DispatcherQueue().TryEnqueue([weakThis, ok, msg]()
                                    {
                                        if (auto s2 = weakThis.get()) s2->UpdateCommunityStatus(ok, msg);
                                    });
                            }
                        };
                }
            };

        this->Loaded([setupCallbacks](auto&&, auto&&) {
            std::lock_guard lock(PopupBlocker::CallbackMutex);
            setupCallbacks();
            });

        m_initialized = true;

        PopupBlocker::SyncFromSettings();
        ReloadRulesFromEngine();

        // 初始化开关时必须屏蔽 Toggled：否则每次进入本页都会走一次「打开即拉取」
        m_initialized = false;
        CommunityRulesToggle().IsOn(AppSettings::ReadInt(L"Blocker", L"CommunityRulesEnabled", 1) == 1);
        m_initialized = true;

        if (CommunityRulesToggle().IsOn()) {
            // 只在从未成功或上次成功超过 12 小时后拉取，避免每次进入本页都请求 GitHub；
            // 失败不记时间，由「重试」按钮或下次进页面立即重试
            if (PopupBlocker::CommunityFetching.load()) {
                CommunityStatusText().Text(L"正在拉取社区规则…");
            }
            else if (PopupBlocker::ShouldFetchCommunityRules()) {
                CommunityStatusText().Text(L"正在拉取社区规则…");
                PopupBlocker::FetchCommunityRulesAsync();
            }
            else {
                CommunityStatusText().Text(winrt::hstring(PopupBlocker::CommunityRulesStatusText()));
                RetryFetchButton().Visibility(Visibility::Collapsed);
            }
        }
    }

    PopupBlocker::Rule PopupBlockerPage::ToEngineRule(RuleItem const& it)
    {
        PopupBlocker::Rule r;
        r.isWhitelist = (it.listType == 1);
        r.fromCommunity = it.fromCommunity;
        r.comment = it.comment;

        if (it.conditions.empty()) {
            r.conditions.push_back(PopupBlocker::RuleCondition{
                PopupBlocker::RuleField::Exe, PopupBlocker::MatchMode::Contains, L"" });
            return r;
        }

        for (auto const& c : it.conditions) {
            PopupBlocker::RuleCondition rc;
            if (c.fieldType == kRandomClassField) {
                rc.field = PopupBlocker::RuleField::Class;
                rc.mode = PopupBlocker::MatchMode::RandomClass;
                rc.pattern.clear();
            }
            else {
                switch (c.fieldType) {
                case 0: rc.field = PopupBlocker::RuleField::Exe; break;
                case 1: rc.field = PopupBlocker::RuleField::Path; break;
                case 2: rc.field = PopupBlocker::RuleField::Title; break;
                default: rc.field = PopupBlocker::RuleField::Class; break;
                }
                switch (c.matchMode) {
                case 0: rc.mode = PopupBlocker::MatchMode::Contains; break;
                case 1: rc.mode = PopupBlocker::MatchMode::Exact; break;
                default: rc.mode = PopupBlocker::MatchMode::Wildcard; break;
                }
                rc.pattern = PopupBlocker::Lower(c.pattern);
            }
            r.conditions.push_back(std::move(rc));
        }
        return r;
    }

    size_t PopupBlockerPage::FindConflictingRule(std::vector<ConditionItem> const& conds, int listType, size_t excludeReal)
    {
        RuleItem normalized{};
        normalized.listType = 0;
        normalized.conditions = conds;
        std::wstring key = PopupBlocker::RuleKey(ToEngineRule(normalized));

        for (size_t i = 0; i < m_rules.size(); ++i)
        {
            if (i == excludeReal) continue;
            if (m_rules[i].listType == listType) continue;
            RuleItem norm{};
            norm.listType = 0;
            norm.conditions = m_rules[i].conditions;
            if (PopupBlocker::RuleKey(ToEngineRule(norm)) == key) return i;
        }
        return kInvalidIndex;
    }

    std::wstring PopupBlockerPage::ConditionLabel(ConditionItem const& c) const
    {
        if (c.fieldType == kRandomClassField) return L"类名随机";
        return std::wstring(FieldLabel(c.fieldType)) + L"|" +
            MatchModeLabel(c.matchMode) + L":" + c.pattern;
    }

    std::wstring PopupBlockerPage::RuleDisplay(RuleItem const& r) const
    {
        std::wstring display = (r.fromCommunity ? L"[社区] " : L"") +
            std::wstring(ListTypeLabel(r.listType)) + L" | ";
        for (size_t i = 0; i < r.conditions.size(); ++i) {
            if (i) display += L" + ";
            display += ConditionLabel(r.conditions[i]);
        }
        return display;
    }

    void PopupBlockerPage::SyncConditionRowEnabled(ConditionRow const& row)
    {
        bool randomClass = row.fieldCombo.SelectedIndex() == kRandomClassField;
        row.modeCombo.Visibility(randomClass ? Visibility::Collapsed : Visibility::Visible);
        row.patternBox.Visibility(randomClass ? Visibility::Collapsed : Visibility::Visible);
    }

    void PopupBlockerPage::AddConditionRow(bool editArea, ConditionItem const& init)
    {
        auto row = std::make_unique<ConditionRow>();

        row->fieldCombo = Controls::ComboBox();
        row->fieldCombo.MinWidth(kFieldComboWidth);
        row->fieldCombo.Items().Append(box_value(hstring(L"进程")));
        row->fieldCombo.Items().Append(box_value(hstring(L"路径")));
        row->fieldCombo.Items().Append(box_value(hstring(L"标题")));
        row->fieldCombo.Items().Append(box_value(hstring(L"类名")));
        row->fieldCombo.Items().Append(box_value(hstring(L"类名随机")));

        row->modeCombo = Controls::ComboBox();
        row->modeCombo.MinWidth(kModeComboWidth);
        row->modeCombo.Items().Append(box_value(hstring(L"包含")));
        row->modeCombo.Items().Append(box_value(hstring(L"精确")));
        row->modeCombo.Items().Append(box_value(hstring(L"通配符")));

        row->patternBox = Controls::TextBox();
        row->patternBox.PlaceholderText(L"如 *pop* 或完整路径");
        row->patternBox.HorizontalAlignment(HorizontalAlignment::Stretch);

        row->removeBtn = Controls::Button();
        row->removeBtn.Content(box_value(hstring(L"✕")));
        row->removeBtn.Padding(ThicknessHelper::FromLengths(8, 4, 8, 4));

        auto grid = Controls::Grid();
        grid.ColumnSpacing(6);
        {
            Controls::ColumnDefinition c0; c0.Width(GridLengthHelper::FromValueAndType(0, GridUnitType::Auto));
            Controls::ColumnDefinition c1; c1.Width(GridLengthHelper::FromValueAndType(0, GridUnitType::Auto));
            Controls::ColumnDefinition c2; c2.Width(GridLengthHelper::FromValueAndType(1, GridUnitType::Star));
            Controls::ColumnDefinition c3; c3.Width(GridLengthHelper::FromValueAndType(0, GridUnitType::Auto));
            grid.ColumnDefinitions().Append(c0);
            grid.ColumnDefinitions().Append(c1);
            grid.ColumnDefinitions().Append(c2);
            grid.ColumnDefinitions().Append(c3);
        }
        Controls::Grid::SetColumn(row->fieldCombo, 0);
        Controls::Grid::SetColumn(row->modeCombo, 1);
        Controls::Grid::SetColumn(row->patternBox, 2);
        Controls::Grid::SetColumn(row->removeBtn, 3);
        grid.Children().Append(row->fieldCombo);
        grid.Children().Append(row->modeCombo);
        grid.Children().Append(row->patternBox);
        grid.Children().Append(row->removeBtn);

        int f = (init.fieldType >= 0 && init.fieldType <= kRandomClassField) ? init.fieldType : 0;
        row->fieldCombo.SelectedIndex(f);
        int m = (init.matchMode >= 0 && init.matchMode <= 2) ? init.matchMode : 0;
        row->modeCombo.SelectedIndex(m);
        row->patternBox.Text(hstring(init.pattern));

        ConditionRow* rowPtr = row.get();
        row->fieldCombo.SelectionChanged(
            [weakThis = get_weak(), rowPtr](IInspectable const&, Controls::SelectionChangedEventArgs const&)
            {
                if (auto self = weakThis.get()) self->SyncConditionRowEnabled(*rowPtr);
            });
        row->removeBtn.Click(
            [weakThis = get_weak(), editArea, rowPtr](IInspectable const&, RoutedEventArgs const&)
            {
                if (auto self = weakThis.get()) self->RemoveConditionRow(editArea, rowPtr);
            });

        SyncConditionRowEnabled(*row);

        (editArea ? m_editConditionsPanel : AddConditionsPanel()).Children().Append(grid);
        (editArea ? m_editRows : m_addRows).push_back(std::move(row));
        UpdateAddConditionButtons();
    }

    void PopupBlockerPage::RemoveConditionRow(bool editArea, ConditionRow* row)
    {
        auto& rows = editArea ? m_editRows : m_addRows;
        auto it = std::find_if(rows.begin(), rows.end(),
            [row](std::unique_ptr<ConditionRow> const& p) { return p.get() == row; });
        if (it == rows.end()) return;

        // 行与面板子元素顺序一一对应
        auto index = static_cast<uint32_t>(it - rows.begin());
        auto panel = editArea ? m_editConditionsPanel : AddConditionsPanel();
        if (index < panel.Children().Size()) panel.Children().RemoveAt(index);

        rows.erase(it);
        if (rows.empty()) AddConditionRow(editArea, ConditionItem{});
        UpdateAddConditionButtons();
    }

    std::vector<PopupBlockerPage::ConditionItem> PopupBlockerPage::ReadConditions(bool editArea)
    {
        std::vector<ConditionItem> out;
        auto& rows = editArea ? m_editRows : m_addRows;
        for (auto const& row : rows) {
            ConditionItem c;
            int f = row->fieldCombo.SelectedIndex();
            if (f < 0) f = 0;
            c.fieldType = f;
            if (f == kRandomClassField) {
                c.matchMode = 0;
                c.pattern.clear();
            }
            else {
                int m = row->modeCombo.SelectedIndex();
                c.matchMode = (m < 0) ? 0 : m;
                c.pattern = std::wstring(row->patternBox.Text());
            }
            out.push_back(std::move(c));
        }
        return out;
    }

    void PopupBlockerPage::PopulateConditions(bool editArea, std::vector<ConditionItem> const& conds)
    {
        (editArea ? m_editConditionsPanel : AddConditionsPanel()).Children().Clear();
        (editArea ? m_editRows : m_addRows).clear();

        for (auto const& c : conds) AddConditionRow(editArea, c);
        if ((editArea ? m_editRows : m_addRows).empty()) AddConditionRow(editArea, ConditionItem{});
        UpdateAddConditionButtons();
    }

    void PopupBlockerPage::UpdateAddConditionButtons()
    {
        if (AddConditionButton()) AddConditionButton().IsEnabled(m_addRows.size() < kMaxConditions);
        if (m_editAddButton) m_editAddButton.IsEnabled(m_editRows.size() < kMaxConditions);

        // 只有一个条件时隐藏该行的删除按钮
        bool showAddRemove = m_addRows.size() > 1;
        for (auto& r : m_addRows) if (r->removeBtn) r->removeBtn.Visibility(showAddRemove ? Visibility::Visible : Visibility::Collapsed);
        bool showEditRemove = m_editRows.size() > 1;
        for (auto& r : m_editRows) if (r->removeBtn) r->removeBtn.Visibility(showEditRemove ? Visibility::Visible : Visibility::Collapsed);
    }

    void PopupBlockerPage::AddCondition_Click(IInspectable const&, RoutedEventArgs const&)
    {
        if (m_addRows.size() >= kMaxConditions) return;
        AddConditionRow(false, ConditionItem{});
    }

    void PopupBlockerPage::AdvancedMode_Changed(IInspectable const&, RoutedEventArgs const&)
    {
        auto ref = AdvancedModeCheck().IsChecked();
        m_advancedAdd = ref ? ref.GetBoolean() : false;
        AppSettings::WriteInt(L"Blocker", L"AddRuleAdvanced", m_advancedAdd ? 1 : 0);
        ApplyAddRuleMode();
    }

    void PopupBlockerPage::ApplyAddRuleMode()
    {
        bool adv = m_advancedAdd;
        AddConditionButton().Visibility(adv ? Visibility::Visible : Visibility::Collapsed);
        AddConditionsPanel().Visibility(adv ? Visibility::Visible : Visibility::Collapsed);
        CommentInput().Visibility(adv ? Visibility::Visible : Visibility::Collapsed);
        PickButton().Visibility(adv ? Visibility::Visible : Visibility::Collapsed);
        SimpleAddPanel().Visibility(adv ? Visibility::Collapsed : Visibility::Visible);

        // 切换模式丢弃上一种模式的临时输入，避免隐藏的条件被「添加」提交
        PopulateConditions(false, std::vector<ConditionItem>{ ConditionItem{} });
        PickInfo().Text(L"");
        PickInfo().Foreground(Media::SolidColorBrush(kTextDimColor));
    }

    void PopupBlockerPage::DragPick_PointerPressed(IInspectable const&,
        winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const& args)
    {
        if (!args.GetCurrentPoint(DragPickButton()).Properties().IsLeftButtonPressed()) return;
        // 延后到按钮指针事件处理完再接管鼠标捕获，否则会被按钮自己的捕获覆盖
        DispatcherQueue().TryEnqueue([weakThis = get_weak()]()
            {
                if (auto self = weakThis.get()) self->BeginDragPick(true);
            });
    }

    void PopupBlockerPage::PickButton_PointerPressed(IInspectable const&,
        winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const& args)
    {
        if (!args.GetCurrentPoint(PickButton()).Properties().IsLeftButtonPressed()) return;
        DispatcherQueue().TryEnqueue([weakThis = get_weak()]()
            {
                if (auto self = weakThis.get()) self->BeginDragPick(false);
            });
    }

    void PopupBlockerPage::BeginDragPick(bool simple)
    {
        // 左键仍按住才进入拖动选窗；快速点击（已松开）直接忽略
        if (!(::GetAsyncKeyState(VK_LBUTTON) & 0x8000)) return;

        auto window = winrt::winui::implementation::App::window;
        if (!window) return;
        auto native = window.try_as<::IWindowNative>();
        HWND hwnd{};
        if (!native || FAILED(native->get_WindowHandle(&hwnd)) || !hwnd) return;

        if (simple)
        {
            WindowPicker::Start(hwnd, [weakThis = get_weak()](WindowPicker::PickResult r)
                {
                    if (auto self = weakThis.get())
                        self->ApplySimplePick(r.exe.empty() ? r.processPath : r.exe, r.title);
                }, true);
        }
        else
        {
            WindowPicker::Start(hwnd, [weakThis = get_weak()](WindowPicker::PickResult r)
                {
                    if (auto self = weakThis.get()) self->ApplyAdvancedPick(r);
                }, true);
        }
    }

    void PopupBlockerPage::ApplySimplePick(std::wstring const& exe, std::wstring const& title)
    {
        if (exe.empty())
        {
            PickInfo().Text(L"⚠ 没有识别到窗口进程，请重试。");
            PickInfo().Foreground(Media::SolidColorBrush(kWarnColor));
            return;
        }

        // 普通模式固定为「进程 精确」单条件，不暴露字段/模式组合
        PopulateConditions(false, std::vector<ConditionItem>{ ConditionItem{ 0, 1, exe } });
        PickInfo().Text(L"已填入：进程 精确 " + exe +
            (title.empty() ? L"" : L"（弹窗标题：" + title + L"）") +
            L"\n点击「添加」保存规则。");
        PickInfo().Foreground(Media::SolidColorBrush(kTextDimColor));
    }

    void PopupBlockerPage::ReloadRulesFromEngine()
    {
        m_rules.clear();
        std::vector<PopupBlocker::Rule> cur;
        { std::lock_guard lock(PopupBlocker::RulesMutex); cur = PopupBlocker::Rules; }
        for (auto const& r : cur)
        {
            RuleItem item{};
            item.listType = r.isWhitelist ? 1 : 0;
            item.fromCommunity = r.fromCommunity;
            item.enabled = r.enabled;
            item.comment = r.comment;
            for (auto const& c : r.conditions) {
                ConditionItem ci;
                if (c.mode == PopupBlocker::MatchMode::RandomClass) {
                    ci.fieldType = kRandomClassField;
                    ci.matchMode = 0;
                    ci.pattern.clear();
                }
                else {
                    ci.fieldType = static_cast<int>(c.field);
                    ci.matchMode = static_cast<int>(c.mode);
                    ci.pattern = c.pattern;
                }
                item.conditions.push_back(std::move(ci));
            }
            if (item.conditions.empty()) item.conditions.push_back(ConditionItem{});
            m_rules.push_back(std::move(item));
        }

        std::stable_partition(m_rules.begin(), m_rules.end(),
            [](RuleItem const& r) { return !r.fromCommunity; });

        RefreshList();
        UpdateCommunityRestoreButtonVisibility();
    }

    void PopupBlockerPage::RefreshList()
    {
        if (!m_rulesScrollViewer) {
            std::function<DependencyObject(DependencyObject)> walk =
                [&](DependencyObject d) -> DependencyObject {
                if (!d) return nullptr;
                if (auto sv = d.try_as<Controls::ScrollViewer>()) return sv;
                int n = Media::VisualTreeHelper::GetChildrenCount(d);
                for (int i = 0; i < n; ++i) {
                    auto r = walk(Media::VisualTreeHelper::GetChild(d, i));
                    if (r) return r;
                }
                return nullptr;
                };
            if (auto found = walk(RulesList())) m_rulesScrollViewer = found.try_as<Controls::ScrollViewer>();
        }
        // 整表重建（改启用开关、编辑规则）时保留滚动位置与选中项
        double savedOffset = m_rulesScrollViewer ? m_rulesScrollViewer.VerticalOffset() : 0.0;
        int savedSelected = RulesList().SelectedIndex();
        size_t prevVisible = m_visibleIndex.size();

        m_buildingRows = true;
        RulesList().Items().Clear();
        m_visibleIndex.clear();

        auto appendItem = [this](size_t i)
            {
                auto const& r = m_rules[i];
                std::wstring display = RuleDisplay(r);

                // 搜索同时匹配规则文本与注释
                std::wstring searchable = display + L" " + r.comment;
                if (!m_searchText.empty() &&
                    PopupBlocker::Lower(searchable).find(m_searchText) == std::wstring::npos)
                    return;

                m_visibleIndex.push_back(i);

                // 行 = [启用开关][规则文本]；代码构建以便行内控件与右键菜单
                auto row = Controls::Grid();
                row.ColumnSpacing(8);

                Controls::ColumnDefinition col0;
                col0.Width(GridLengthHelper::Auto());
                Controls::ColumnDefinition col1;
                col1.Width(GridLengthHelper::FromValueAndType(1, GridUnitType::Star));
                row.ColumnDefinitions().Append(col0);
                row.ColumnDefinitions().Append(col1);

                auto toggle = Controls::ToggleSwitch();
                toggle.MinWidth(0);
                toggle.OnContent(box_value(hstring(L"")));
                toggle.OffContent(box_value(hstring(L"")));
                toggle.IsOn(r.enabled);
                toggle.VerticalAlignment(VerticalAlignment::Center);
                toggle.Tag(box_value(static_cast<int64_t>(i)));
                toggle.Toggled({ get_weak(), &PopupBlockerPage::RuleToggle_Toggled });

                auto tb = Controls::TextBlock();
                tb.Text(hstring(display));
                tb.TextWrapping(TextWrapping::Wrap);
                if (!r.enabled) tb.Opacity(0.45);

                // 注释作为次要行显示（暗色小字），无注释则不显示
                auto textPanel = Controls::StackPanel();
                textPanel.Spacing(2);
                textPanel.VerticalAlignment(VerticalAlignment::Center);
                textPanel.Children().Append(tb);
                if (!r.comment.empty()) {
                    auto commentTb = Controls::TextBlock();
                    commentTb.Text(hstring(r.comment));
                    commentTb.TextWrapping(TextWrapping::Wrap);
                    commentTb.FontSize(12.0);
                    commentTb.Foreground(Media::SolidColorBrush(kTextDimColor));
                    if (!r.enabled) commentTb.Opacity(0.45);
                    textPanel.Children().Append(commentTb);
                }

                auto menu = Controls::MenuFlyout();
                auto miEdit = Controls::MenuFlyoutItem();
                miEdit.Text(L"编辑");
                miEdit.Click({ get_weak(), &PopupBlockerPage::EditRule_Click });
                auto miDel = Controls::MenuFlyoutItem();
                miDel.Text(L"删除");
                miDel.Click({ get_weak(), &PopupBlockerPage::DeleteRule_Click });
                menu.Items().Append(miEdit);
                menu.Items().Append(miDel);
                textPanel.ContextFlyout(menu);

                Controls::Grid::SetColumn(toggle, 0);
                Controls::Grid::SetColumn(textPanel, 1);
                row.Children().Append(toggle);
                row.Children().Append(textPanel);
                RulesList().Items().Append(row);
            };

        for (size_t i = 0; i < m_rules.size(); ++i)
            if (!m_rules[i].fromCommunity) appendItem(i);
        for (size_t i = 0; i < m_rules.size(); ++i)
            if (m_rules[i].fromCommunity) appendItem(i);

        m_buildingRows = false;
        if (savedSelected >= 0 && savedSelected < static_cast<int>(RulesList().Items().Size()))
            RulesList().SelectedIndex(savedSelected);
        if (savedOffset > 0 && m_visibleIndex.size() == prevVisible) {
            RulesList().UpdateLayout();
            m_rulesScrollViewer.ChangeView(nullptr, savedOffset, nullptr, true);
        }
        UpdateCommunityRestoreButtonVisibility();
    }

    // 行内启用/停用开关；停用只改标志、保留规则，引擎索引会跳过停用规则
    void PopupBlockerPage::RuleToggle_Toggled(IInspectable const& sender, RoutedEventArgs const&)
    {
        if (m_buildingRows) return;
        auto toggle = sender.try_as<Controls::ToggleSwitch>();
        if (!toggle) return;

        auto tag = toggle.Tag();
        if (!tag) return;
        size_t real = static_cast<size_t>(unbox_value<int64_t>(tag));
        if (real >= m_rules.size()) return;

        bool enable = toggle.IsOn();
        if (m_rules[real].enabled == enable) return;

        std::wstring key = PopupBlocker::RuleKey(ToEngineRule(m_rules[real]));
        PopupBlocker::MutateRules([&](std::vector<PopupBlocker::Rule>& rules, std::vector<std::wstring>&) {
            for (auto& r : rules)
                if (PopupBlocker::RuleKey(r) == key) { r.enabled = enable; break; }
        });

        ReloadRulesFromEngine();
    }

    void PopupBlockerPage::SelectRuleByRealIndex(size_t real)
    {
        if (real >= m_rules.size()) return;

        // 若该规则被搜索过滤掉，先清空搜索以便显示
        // 清空搜索时也取消未触发的防抖，避免稍后再刷一次
        m_pendingSearch.clear();
        if (m_searchTimer) m_searchTimer.Stop();
        if (!m_searchText.empty())
        {
            SearchInput().Text(L"");
            m_searchText.clear();
            RefreshList();
        }

        for (size_t v = 0; v < m_visibleIndex.size(); ++v)
        {
            if (m_visibleIndex[v] == real)
            {
                RulesList().SelectedIndex(static_cast<int>(v));
                if (auto item = RulesList().Items().GetAt(static_cast<uint32_t>(v)))
                    RulesList().ScrollIntoView(item);
                return;
            }
        }
    }

    winrt::fire_and_forget PopupBlockerPage::PromptConflictEdit(size_t real)
    {
        auto lifetime = get_strong();
        if (real >= m_rules.size()) co_return;

        auto xamlRoot = this->XamlRoot();
        if (!xamlRoot) co_return;

        auto const& r = m_rules[real];
        std::wstring display = RuleDisplay(r);
        auto conflictText = Controls::TextBlock();
        conflictText.TextWrapping(TextWrapping::Wrap);
        conflictText.Text(hstring(
            L"已存在相同内容的相反名单规则：\n" + display +
            L"\n\n是否打开该规则进行编辑？（白名单优先，不处理则该窗口将被放行。）"));

        // 代码创建：声明在页面 XAML 树里的 ContentDialog 无入场动画（WinUI #8476 §9）
        Controls::ContentDialog conflictDialog;
        conflictDialog.Title(box_value(hstring(L"规则冲突")));
        conflictDialog.PrimaryButtonText(L"编辑该规则");
        conflictDialog.CloseButtonText(L"取消");
        conflictDialog.DefaultButton(Controls::ContentDialogButton::Primary);
        conflictDialog.Content(conflictText);
        ApplyDefaultDialogStyle(conflictDialog);
        conflictDialog.XamlRoot(xamlRoot);
        auto result = co_await conflictDialog.ShowAsync();
        if (result != Controls::ContentDialogResult::Primary) co_return;

        // 重置"添加规则"栏目
        PopulateConditions(false, std::vector<ConditionItem>{ ConditionItem{} });
        ListTypeCombo().SelectedIndex(0);
        PickInfo().Text(L"");
        PickInfo().Foreground(Media::SolidColorBrush(kTextDimColor));

        SelectRuleByRealIndex(real);
        OpenEditDialog(real);
    }

    void PopupBlockerPage::EnableToggle_Toggled(IInspectable const&, RoutedEventArgs const&)
    {
        auto self = get_strong();
        if (!self) return;

        bool on = EnableToggle().IsOn();
        AppSettings::WriteInt(L"Blocker", L"Enabled", on ? 1 : 0);
        if (on)
        {
            PopupBlocker::StartEngine();
            RefreshStatus();
        }
        else
        {
            PopupBlocker::Stop();
            RefreshStatus();
        }
    }

    void PopupBlockerPage::CommunityRulesToggle_Toggled(IInspectable const&, RoutedEventArgs const&)
    {
        auto self = get_strong();
        if (!self) return;

        if (!m_initialized) return;
        bool on = CommunityRulesToggle().IsOn();
        AppSettings::WriteInt(L"Blocker", L"CommunityRulesEnabled", on ? 1 : 0);

        if (on) {
            CommunityStatusText().Text(L"正在拉取社区规则…");
            RetryFetchButton().Visibility(Visibility::Collapsed);
            PopupBlocker::FetchCommunityRulesAsync();
        }
        else {
            CommunityStatusText().Text(L"");
            RetryFetchButton().Visibility(Visibility::Collapsed);

            PopupBlocker::MutateRules([&](std::vector<PopupBlocker::Rule>& rules, std::vector<std::wstring>&) {
                rules.erase(std::remove_if(rules.begin(), rules.end(),
                    [](PopupBlocker::Rule const& r) { return r.fromCommunity; }), rules.end());
            });
            ReloadRulesFromEngine();
        }
    }

    void PopupBlockerPage::UpdateCommunityStatus(bool ok, std::wstring const& msg)
    {
        auto self = get_strong();
        if (!self) return;

        if (!CommunityRulesToggle().IsOn()) {
            CommunityStatusText().Text(L"");
            RetryFetchButton().Visibility(Visibility::Collapsed);
            return;
        }
        if (ok) {
            CommunityStatusText().Text(L"社区规则已更新，新增 " + winrt::hstring(msg) + L" 条");
            CommunityStatusText().Foreground(Media::SolidColorBrush(
                kTextDimColor));
            RetryFetchButton().Visibility(Visibility::Collapsed);
            ReloadRulesFromEngine();
        }
        else {
            CommunityStatusText().Text(L"社区规则拉取失败：" + winrt::hstring(msg));
            CommunityStatusText().Foreground(Media::SolidColorBrush(
                kWarnColor));
            RetryFetchButton().Visibility(Visibility::Visible);
        }
    }

    void PopupBlockerPage::RetryFetchButton_Click(IInspectable const&, RoutedEventArgs const&)
    {
        auto self = get_strong();
        if (!self) return;

        CommunityStatusText().Text(L"正在拉取社区规则…");
        RetryFetchButton().Visibility(Visibility::Collapsed);
        PopupBlocker::FetchCommunityRulesAsync();
    }

    void PopupBlockerPage::EditRule_Click(IInspectable const&, RoutedEventArgs const&)
    {
        size_t real = kInvalidIndex;
        if (m_rightClickRealIndex != kInvalidIndex && m_rightClickRealIndex < m_rules.size())
        {
            real = m_rightClickRealIndex;
            m_rightClickRealIndex = kInvalidIndex;
        }
        else
        {
            int idx = RulesList().SelectedIndex();
            if (idx < 0 || idx >= static_cast<int>(m_visibleIndex.size())) return;
            real = m_visibleIndex[static_cast<size_t>(idx)];
        }

        OpenEditDialog(real);
    }

    void PopupBlockerPage::AddRule_Click(IInspectable const&, RoutedEventArgs const&)
    {
        std::vector<ConditionItem> conds = ReadConditions(false);
        if (conds.empty()) conds.push_back(ConditionItem{});

        if (!m_advancedAdd && conds.size() == 1 && conds[0].pattern.empty()) {
            PickInfo().Text(L"⚠ 请先把「拖动选取窗口」按钮拖到目标弹窗上。");
            PickInfo().Foreground(Media::SolidColorBrush(kWarnColor));
            return;
        }

        for (auto const& c : conds) {
            if (c.fieldType != kRandomClassField && c.pattern.empty()) {
                PickInfo().Text(L"⚠ 模式串不能为空，未添加。");
                PickInfo().Foreground(Media::SolidColorBrush(
                    kWarnColor));
                return;
            }
        }

        int listType = ListTypeCombo().SelectedIndex();

        size_t conflictReal = FindConflictingRule(conds, listType, kInvalidIndex);

        if (conflictReal != kInvalidIndex)
        {
            // 有冲突：不添加新规则，弹确认框询问是否编辑冲突规则
            PickInfo().Text(L"⚠ 检测到冲突：已存在相同内容的相反名单规则。");
            PickInfo().Foreground(Media::SolidColorBrush(
                kWarnColor));
            PromptConflictEdit(conflictReal);
            return;
        }

        RuleItem item{};
        item.listType = listType;
        item.conditions = conds;
        item.fromCommunity = false;
        item.comment = std::wstring(CommentInput().Text());
        PopupBlocker::Rule nr = ToEngineRule(item);
        bool added = false;
        PopupBlocker::MutateRules([&](std::vector<PopupBlocker::Rule>& rules, std::vector<std::wstring>&) {
            std::wstring k = PopupBlocker::RuleKey(nr);
            bool exists = std::any_of(rules.begin(), rules.end(),
                [&](PopupBlocker::Rule const& e) { return PopupBlocker::RuleKey(e) == k; });
            if (!exists) { rules.push_back(nr); added = true; }
        });

        PopulateConditions(false, std::vector<ConditionItem>{ ConditionItem{} });
        CommentInput().Text(L"");
        ReloadRulesFromEngine();

        if (!added) {
            PickInfo().Text(L"⚠ 相同规则已存在，未重复添加。");
            PickInfo().Foreground(Media::SolidColorBrush(
                kWarnColor));
            return;
        }

        PickInfo().Text(L"");
        PickInfo().Foreground(Media::SolidColorBrush(
            kTextDimColor));
    }

    void PopupBlockerPage::DeleteRule_Click(IInspectable const&, RoutedEventArgs const&)
    {
        size_t real = kInvalidIndex;
        if (m_rightClickRealIndex != kInvalidIndex && m_rightClickRealIndex < m_rules.size())
        {
            real = m_rightClickRealIndex;
            m_rightClickRealIndex = kInvalidIndex;
        }
        else
        {
            int idx = RulesList().SelectedIndex();
            if (idx < 0 || idx >= static_cast<int>(m_visibleIndex.size())) return;
            real = m_visibleIndex[static_cast<size_t>(idx)];
        }

        std::wstring key = PopupBlocker::RuleKey(ToEngineRule(m_rules[real]));
        bool fromCommunity = m_rules[real].fromCommunity;
        PopupBlocker::MutateRules([&](std::vector<PopupBlocker::Rule>& rules, std::vector<std::wstring>& removed) {
            if (fromCommunity) removed.push_back(key);
            rules.erase(std::remove_if(rules.begin(), rules.end(),
                [&](PopupBlocker::Rule const& r) { return PopupBlocker::RuleKey(r) == key; }), rules.end());
        });

        ReloadRulesFromEngine();
    }

    void PopupBlockerPage::ApplyAdvancedPick(WindowPicker::PickResult const& r)
    {
        if (m_addRows.empty()) AddConditionRow(false, ConditionItem{});
        ConditionRow* row = m_addRows.back().get();
        int fieldIdx = row->fieldCombo.SelectedIndex();
        if (fieldIdx == kRandomClassField && m_addRows.size() < kMaxConditions) {
            // 最后一行是"类名随机"，无法填入模式串，新增一行承载
            AddConditionRow(false, ConditionItem{});
            row = m_addRows.back().get();
            fieldIdx = row->fieldCombo.SelectedIndex();
        }

        std::wstring value;
        switch (fieldIdx) {
        case 0:  value = r.exe;         break;
        case 1:  value = r.processPath; break;
        case 2:  value = r.title;       break;
        default: value = r.className;   break;
        }
        if (value.empty()) value = r.exe;

        row->patternBox.Text(hstring(value));

        std::wstring judgement;
        if (r.hwnd && ::IsWindow(r.hwnd)) {
            auto features = HeuristicScorer::ExtractFeatures(r.hwnd);
            std::wstring detail;
            int score = HeuristicScorer::ScoreWindow(features, detail);
            judgement = L"heuristic: " + std::to_wstring(score);
            if (!detail.empty()) judgement += L" (" + detail + L")";
            judgement += L"\nml: ";
            if (!PopupBlocker::MLHeuristic) judgement += L"未启用";
            else if (HeuristicML::GetInstance().Version().empty()) judgement += L"模型未加载";
            else if (score < PopupBlocker::kMLArbitrationLow || score > PopupBlocker::kMLArbitrationHigh)
                judgement += L"跳过（分数不在仲裁区间）";
            else judgement += HeuristicML::GetInstance().Predict(r.hwnd, 0) ? L"弹窗" : L"非弹窗";
        }

        PickInfo().Text(L"exe: " + r.exe +
            L"\npath: " + r.processPath +
            L"\nclass: " + r.className +
            L"\ntitle: " + r.title +
            (judgement.empty() ? L"" : L"\n" + judgement));
        PickInfo().Foreground(Media::SolidColorBrush(
            kTextDimColor));
    }

    void PopupBlockerPage::SearchInput_TextChanged(IInspectable const&,
        Controls::TextChangedEventArgs const&)
    {
        m_pendingSearch = PopupBlocker::Lower(std::wstring(SearchInput().Text()));
        m_searchTimer.Stop();
        m_searchTimer.Start();
    }

    void PopupBlockerPage::SearchTimer_Tick(IInspectable const&, IInspectable const&)
    {
        if (m_searchTimer) m_searchTimer.Stop();
        if (m_pendingSearch == m_searchText) return;
        m_searchText = m_pendingSearch;
        RefreshList();
    }

    void PopupBlockerPage::OpenIO_Click(IInspectable const&, RoutedEventArgs const&)
    {
        Frame().Navigate(xaml_typename<winui::RuleIOPage>());
    }

    void PopupBlockerPage::StatusTimer_Tick(IInspectable const&, IInspectable const&)
    {
        if (PopupBlocker::ShuttingDown.load()) return;

        auto self = get_strong();
        if (!self) return;
        RefreshStatus();
    }

    void PopupBlockerPage::RefreshStatus()
    {
        auto self = get_strong();
        if (!self) return;

        bool enabled = AppSettings::ReadInt(L"Blocker", L"Enabled", 0) == 1;
        bool paused = PopupBlocker::Paused.load();

        using namespace winrt::Microsoft::UI::Xaml::Controls;

        if (!enabled) {
            ApplyStatus(InfoBarSeverity::Informational, L"拦截已关闭", L"当前不会拦截任何弹窗。", false);
        }
        else if (paused) {
            long long deadline = PopupBlocker::PauseDeadlineMs.load();
            long long now = PopupBlocker::NowMs();
            long long remaining = deadline - now;
            if (remaining < 0) remaining = 0;

            int totalSeconds = static_cast<int>(remaining / 1000);
            int minutes = totalSeconds / 60;
            int seconds = totalSeconds % 60;

            std::wstring msg = L"将在 " + std::to_wstring(minutes) + L" 分 "
                + std::to_wstring(seconds) + L" 秒后自动恢复拦截。";
            ApplyStatus(InfoBarSeverity::Warning, L"拦截已暂停", msg, true);
        }
        else {
            ApplyStatus(InfoBarSeverity::Success, L"拦截运行中", L"正在实时监控并拦截弹窗。", false);
        }
    }

    // 只在内容变化时写 InfoBar 属性（定时器 2Hz 调用，避免无意义的 UI 通知）
    void PopupBlockerPage::ApplyStatus(Controls::InfoBarSeverity severity,
        std::wstring const& title, std::wstring const& message, bool showResume)
    {
        int sev = static_cast<int>(severity);
        if (m_statusValid && sev == m_statusSeverity &&
            title == m_statusTitle && message == m_statusMessage &&
            showResume == m_statusHasAction)
            return;

        m_statusSeverity = sev;
        m_statusTitle = title;
        m_statusMessage = message;
        m_statusHasAction = showResume;
        m_statusValid = true;

        StatusInfoBar().Severity(severity);
        StatusInfoBar().Title(winrt::hstring(title));
        StatusInfoBar().Message(winrt::hstring(message));
        StatusInfoBar().ActionButton(showResume ? m_resumeButton : nullptr);
    }

    void PopupBlockerPage::ResumeButton_Click(IInspectable const&, RoutedEventArgs const&)
    {
        PopupBlocker::ResumeNow();
        RefreshStatus();
    }

    void PopupBlockerPage::OnNavigatedTo(winrt::Microsoft::UI::Xaml::Navigation::NavigationEventArgs const&)
    {
        // ReloadRulesFromEngine() 内部已 RefreshList()，不要再刷一次（整表重建）
        ReloadRulesFromEngine();

        // 从日志页跳转过来时，把该条日志的进程名填进搜索框，直接筛出相关规则
        if (!PendingSearch.empty())
        {
            auto pending = PendingSearch;
            PendingSearch.clear();
            SearchInput().Text(hstring(pending));
        }
    }

    // 事件挂在 ListView 上（C++/WinRT 的 RightTapped/DoubleTapped 委托无可用构造函数），
    // 由 OriginalSource 沿可视树回溯到所在 ListViewItem，再用 IndexFromContainer 取行号。
    static Controls::ListViewItem FindRuleRowContainer(winrt::Windows::Foundation::IInspectable const& source)
    {
        auto cur = source.try_as<DependencyObject>();
        while (cur)
        {
            if (auto li = cur.try_as<Controls::ListViewItem>()) return li;
            cur = Media::VisualTreeHelper::GetParent(cur);
        }
        return nullptr;
    }

    void PopupBlockerPage::RuleItem_RightTapped(winrt::Windows::Foundation::IInspectable const&,
        winrt::Microsoft::UI::Xaml::Input::RightTappedRoutedEventArgs const& args)
    {
        m_rightClickRealIndex = kInvalidIndex;
        auto container = FindRuleRowContainer(args.OriginalSource());
        if (!container) return;
        int idx = RulesList().IndexFromContainer(container);
        if (idx < 0 || idx >= static_cast<int>(m_visibleIndex.size())) return;
        m_rightClickRealIndex = m_visibleIndex[static_cast<size_t>(idx)];
        RulesList().SelectedIndex(idx);
    }

    void PopupBlockerPage::RuleItem_DoubleTapped(winrt::Windows::Foundation::IInspectable const&,
        winrt::Microsoft::UI::Xaml::Input::DoubleTappedRoutedEventArgs const& args)
    {
        auto container = FindRuleRowContainer(args.OriginalSource());
        if (!container) return;
        int idx = RulesList().IndexFromContainer(container);
        if (idx < 0 || idx >= static_cast<int>(m_visibleIndex.size())) return;
        OpenEditDialog(m_visibleIndex[static_cast<size_t>(idx)]);
    }

    // “编辑规则”对话框改为代码创建（EntireControlInPopup + 显式 Style），恢复首次弹出入场动画
    Controls::ContentDialog PopupBlockerPage::CreateEditDialog()
    {
        auto listType = Controls::ComboBox();
        listType.MinWidth(kListTypeComboWidth);
        listType.Items().Append(box_value(hstring(L"黑名单")));
        listType.Items().Append(box_value(hstring(L"白名单")));
        m_editListType = listType;

        auto panel = Controls::StackPanel();
        panel.Spacing(6);
        m_editConditionsPanel = panel;
        auto scroll = Controls::ScrollViewer();
        scroll.MaxHeight(kCondPanelMaxHeight);
        scroll.Content(panel);

        auto addBtn = Controls::Button();
        addBtn.Content(box_value(hstring(L"+ 添加条件")));
        addBtn.Click([weakThis = get_weak()](IInspectable const&, RoutedEventArgs const&)
            {
                if (auto self = weakThis.get())
                    if (self->m_editRows.size() < kMaxConditions) self->AddConditionRow(true, ConditionItem{});
            });
        m_editAddButton = addBtn;

        auto commentBox = Controls::TextBox();
        commentBox.PlaceholderText(L"注释（可选，说明该规则用途）");
        m_editCommentBox = commentBox;

        auto note = Controls::TextBlock();
        note.Text(hstring(L"该规则来自社区规则库，保存后将转为本地规则。"));
        note.TextWrapping(TextWrapping::Wrap);
        note.Visibility(Visibility::Collapsed);
        m_editCommunityNote = note;

        auto content = Controls::StackPanel();
        content.Spacing(12);
        auto topRow = Controls::StackPanel();
        topRow.Orientation(Controls::Orientation::Horizontal);
        topRow.Spacing(8);
        topRow.Children().Append(listType);
        content.Children().Append(topRow);
        content.Children().Append(scroll);
        content.Children().Append(commentBox);
        content.Children().Append(addBtn);
        content.Children().Append(note);

        Controls::ContentDialog dlg;
        dlg.Title(box_value(hstring(L"编辑规则")));
        dlg.PrimaryButtonText(L"保存");
        dlg.CloseButtonText(L"取消");
        dlg.DefaultButton(Controls::ContentDialogButton::Primary);
        dlg.Content(content);
        ApplyDefaultDialogStyle(dlg);
        return dlg;
    }

    winrt::fire_and_forget PopupBlockerPage::OpenEditDialog(size_t real)
    {
        auto lifetime = get_strong();
        if (real >= m_rules.size()) co_return;
        auto const& it = m_rules[real];

        auto xamlRoot = this->XamlRoot();
        if (!xamlRoot) co_return;

        auto editDialog = CreateEditDialog();
        editDialog.XamlRoot(xamlRoot);
        m_editListType.SelectedIndex(it.listType);
        PopulateConditions(true, it.conditions);
        m_editCommentBox.Text(hstring(it.comment));
        m_editCommunityNote.Visibility(it.fromCommunity ? Visibility::Visible : Visibility::Collapsed);

        auto result = co_await editDialog.ShowAsync();
        if (result != Controls::ContentDialogResult::Primary) co_return;

        std::vector<ConditionItem> conds = ReadConditions(true);
        if (conds.empty()) conds.push_back(ConditionItem{});

        for (auto const& c : conds)
        {
            if (c.fieldType != kRandomClassField && c.pattern.empty())
            {
                PickInfo().Text(L"⚠ 模式串不能为空，未保存。");
                PickInfo().Foreground(Media::SolidColorBrush(kWarnColor));
                co_return;
            }
        }

        int listType = m_editListType.SelectedIndex();

        RuleItem updatedItem{};
        updatedItem.listType = listType;
        updatedItem.conditions = conds;
        updatedItem.fromCommunity = false;
        updatedItem.comment = std::wstring(m_editCommentBox.Text());

        size_t conflictReal = FindConflictingRule(conds, listType, real);
        bool conflict = (conflictReal != kInvalidIndex);

        std::wstring oldKey = PopupBlocker::RuleKey(ToEngineRule(m_rules[real]));
        bool oldCommunity = m_rules[real].fromCommunity;
        std::wstring conflictKey;
        if (conflict) conflictKey = PopupBlocker::RuleKey(ToEngineRule(m_rules[conflictReal]));
        PopupBlocker::Rule updated = ToEngineRule(updatedItem);
        PopupBlocker::MutateRules([&](std::vector<PopupBlocker::Rule>& rules, std::vector<std::wstring>& removed) {
            if (oldCommunity) removed.push_back(oldKey);
            auto it = std::find_if(rules.begin(), rules.end(),
                [&](PopupBlocker::Rule const& r) { return PopupBlocker::RuleKey(r) == oldKey; });
            if (it != rules.end()) *it = updated;
            else rules.push_back(updated);
        });

        ReloadRulesFromEngine();

        if (conflict) {
            size_t conflictRealAfter = kInvalidIndex;
            for (size_t i = 0; i < m_rules.size(); ++i)
                if (PopupBlocker::RuleKey(ToEngineRule(m_rules[i])) == conflictKey) { conflictRealAfter = i; break; }
            if (conflictRealAfter != kInvalidIndex) SelectRuleByRealIndex(conflictRealAfter);
            PickInfo().Text(L"⚠ 已选中冲突规则：已存在相同内容的相反名单规则；白名单优先，该窗口将被放行。");
            PickInfo().Foreground(Media::SolidColorBrush(kWarnColor));
        }
        else {
            PickInfo().Text(L"");
        }
    }

    void PopupBlockerPage::RestoreCommunity_Click(IInspectable const&, RoutedEventArgs const&)
    {
        bool had = false;
        PopupBlocker::MutateRules([&](std::vector<PopupBlocker::Rule>&, std::vector<std::wstring>& removed) {
            had = !removed.empty();
            removed.clear();
        });

        if (had) {
            UpdateCommunityRestoreButtonVisibility();
            CommunityStatusText().Text(L"正在重新合并社区规则…");
            RetryFetchButton().Visibility(Visibility::Collapsed);

            PopupBlocker::FetchCommunityRulesAsync();
        }
    }

    void PopupBlockerPage::UpdateCommunityRestoreButtonVisibility()
    {
        bool hasTombs = false;
        {
            std::lock_guard lock(PopupBlocker::RulesMutex);
            hasTombs = !PopupBlocker::CommunityRemoved.empty();
        }
        if (RestoreCommunityButton()) {
            RestoreCommunityButton().Visibility(hasTombs ? Visibility::Visible : Visibility::Collapsed);
        }
    }
}