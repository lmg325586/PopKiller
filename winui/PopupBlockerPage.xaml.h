#pragma once

#include "PopupBlockerPage.g.h"
#include <string>
#include <vector>
#include <chrono>
#include <memory>
#include "PopupBlocker.h"

namespace WindowPicker { struct PickResult; }

namespace winrt::winui::implementation
{
    struct PopupBlockerPage : PopupBlockerPageT<PopupBlockerPage>
    {
        PopupBlockerPage();
        ~PopupBlockerPage();

        void EnableToggle_Toggled(winrt::Windows::Foundation::IInspectable const& sender,
            winrt::Microsoft::UI::Xaml::RoutedEventArgs const& args);
        void AddRule_Click(winrt::Windows::Foundation::IInspectable const& sender,
            winrt::Microsoft::UI::Xaml::RoutedEventArgs const& args);
        void DeleteRule_Click(winrt::Windows::Foundation::IInspectable const& sender,
            winrt::Microsoft::UI::Xaml::RoutedEventArgs const& args);
        void SearchInput_TextChanged(winrt::Windows::Foundation::IInspectable const& sender,
            winrt::Microsoft::UI::Xaml::Controls::TextChangedEventArgs const& args);
        void CommunityRulesToggle_Toggled(winrt::Windows::Foundation::IInspectable const& sender,
            winrt::Microsoft::UI::Xaml::RoutedEventArgs const& args);
        void RetryFetchButton_Click(winrt::Windows::Foundation::IInspectable const& sender,
            winrt::Microsoft::UI::Xaml::RoutedEventArgs const& args);
        void EditRule_Click(winrt::Windows::Foundation::IInspectable const& sender,
            winrt::Microsoft::UI::Xaml::RoutedEventArgs const& args);
        void OpenIO_Click(winrt::Windows::Foundation::IInspectable const& sender,
            winrt::Microsoft::UI::Xaml::RoutedEventArgs const& args);
        void AddCondition_Click(winrt::Windows::Foundation::IInspectable const& sender,
            winrt::Microsoft::UI::Xaml::RoutedEventArgs const& args);
        void AdvancedMode_Changed(winrt::Windows::Foundation::IInspectable const& sender,
            winrt::Microsoft::UI::Xaml::RoutedEventArgs const& args);
        void DragPick_PointerPressed(winrt::Windows::Foundation::IInspectable const& sender,
            winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const& args);
        void PickButton_PointerPressed(winrt::Windows::Foundation::IInspectable const& sender,
            winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const& args);

        winrt::Microsoft::UI::Xaml::DispatcherTimer m_statusTimer{ nullptr };
        void StatusTimer_Tick(winrt::Windows::Foundation::IInspectable const& sender,
            winrt::Windows::Foundation::IInspectable const& e);
        winrt::Microsoft::UI::Xaml::Controls::Button m_resumeButton{ nullptr };
        void RefreshStatus();
        void ResumeButton_Click(winrt::Windows::Foundation::IInspectable const& sender,
            winrt::Microsoft::UI::Xaml::RoutedEventArgs const& e);

        // 从日志页跳转时携带的搜索词（进程名），导航后填入搜索框并清空
        static std::wstring PendingSearch;

        void OnNavigatedTo(winrt::Microsoft::UI::Xaml::Navigation::NavigationEventArgs const& e);

        void RuleItem_RightTapped(winrt::Windows::Foundation::IInspectable const& sender,
            winrt::Microsoft::UI::Xaml::Input::RightTappedRoutedEventArgs const& args);
        void RuleItem_DoubleTapped(winrt::Windows::Foundation::IInspectable const& sender,
            winrt::Microsoft::UI::Xaml::Input::DoubleTappedRoutedEventArgs const& args);
        void RuleToggle_Toggled(winrt::Windows::Foundation::IInspectable const& sender,
            winrt::Microsoft::UI::Xaml::RoutedEventArgs const& args);

        void RestoreCommunity_Click(winrt::Windows::Foundation::IInspectable const& sender,
            winrt::Microsoft::UI::Xaml::RoutedEventArgs const& args);
        void UpdateCommunityRestoreButtonVisibility();

    private:
        void UpdateCommunityStatus(bool ok, std::wstring const& msg);
        void RefreshList();
        void ReloadRulesFromEngine();
        void SelectRuleByRealIndex(size_t real);

        struct ConditionItem {
            int fieldType{ 0 };      // 0 exe,1 path,2 title,3 class,4 类名随机
            int matchMode{ 0 };      // 0 contains,1 exact,2 wildcard；fieldType==4 时忽略
            std::wstring pattern;    // fieldType==4 时为空
        };

        struct RuleItem {
            int listType{ 0 };
            std::vector<ConditionItem> conditions;  // >=1
            bool fromCommunity{ false };
            bool enabled{ true };
            std::wstring comment;
        };

        struct ConditionRow {
            winrt::Microsoft::UI::Xaml::Controls::ComboBox fieldCombo{ nullptr };
            winrt::Microsoft::UI::Xaml::Controls::ComboBox modeCombo{ nullptr };
            winrt::Microsoft::UI::Xaml::Controls::TextBox patternBox{ nullptr };
            winrt::Microsoft::UI::Xaml::Controls::Button removeBtn{ nullptr };
        };
        std::vector<std::unique_ptr<ConditionRow>> m_addRows, m_editRows;

        // “编辑规则”对话框改为代码创建（避免声明在页面 XAML 树里导致的入场动画缺失，WinUI #8476 §9）
        winrt::Microsoft::UI::Xaml::Controls::ComboBox m_editListType{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::StackPanel m_editConditionsPanel{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button m_editAddButton{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_editCommunityNote{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox m_editCommentBox{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ContentDialog CreateEditDialog();

        void AddConditionRow(bool editArea, ConditionItem const& init);
        void RemoveConditionRow(bool editArea, ConditionRow* row);
        void SyncConditionRowEnabled(ConditionRow const& row);
        std::vector<ConditionItem> ReadConditions(bool editArea);
        void PopulateConditions(bool editArea, std::vector<ConditionItem> const& conds);
        void UpdateAddConditionButtons();
        void ApplyAddRuleMode();
        void BeginDragPick(bool simple);
        void ApplySimplePick(std::wstring const& exe, std::wstring const& title);
        void ApplyAdvancedPick(WindowPicker::PickResult const& r);
        bool m_advancedAdd{ false };   // 添加规则：高级模式（完整条件编辑）；关=普通拖动选取
        std::wstring ConditionLabel(ConditionItem const& c) const;
        std::wstring RuleDisplay(RuleItem const& r) const;

        PopupBlocker::Rule ToEngineRule(RuleItem const& it);

        // 在 m_rules 中查找与 conds 同内容（忽略名单类型）但名单类型相反的规则；
        // 返回其真实下标，kInvalidIndex 表示无冲突。excludeReal 用于编辑场景排除自身。
        size_t FindConflictingRule(std::vector<ConditionItem> const& conds, int listType, size_t excludeReal);

        winrt::fire_and_forget OpenEditDialog(size_t real);
        winrt::fire_and_forget PromptConflictEdit(size_t real);

        bool m_initialized{ false };


        // 状态栏缓存：内容未变化时不重复设置 InfoBar 属性
        int m_statusSeverity{ -1 };
        std::wstring m_statusTitle;
        std::wstring m_statusMessage;
        bool m_statusHasAction{ false };
        bool m_statusValid{ false };

        winrt::Microsoft::UI::Xaml::DispatcherTimer m_searchTimer{ nullptr };
        std::wstring m_pendingSearch;

        void ApplyStatus(winrt::Microsoft::UI::Xaml::Controls::InfoBarSeverity severity,
            std::wstring const& title, std::wstring const& message, bool showResume);
        void SearchTimer_Tick(winrt::Windows::Foundation::IInspectable const& sender,
            winrt::Windows::Foundation::IInspectable const& e);

        std::vector<RuleItem> m_rules;
        std::wstring m_searchText;
        std::vector<size_t> m_visibleIndex;

        // 构建规则行时抑制 ToggleSwitch.Toggled 回调
        bool m_buildingRows{ false };
        winrt::Microsoft::UI::Xaml::Controls::ScrollViewer m_rulesScrollViewer{ nullptr };

        size_t m_rightClickRealIndex{ (size_t)-1 };

    };
}

namespace winrt::winui::factory_implementation
{
    struct PopupBlockerPage : PopupBlockerPageT<PopupBlockerPage, implementation::PopupBlockerPage>
    {
    };
}