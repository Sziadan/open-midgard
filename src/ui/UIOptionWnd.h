#pragma once

#include "UIFrameWnd.h"
#include "UIShopCommon.h"
#include "render3d/GraphicsSettings.h"
#include "render3d/RenderBackend.h"

#include <string>
#include <vector>
#include "platform/WindowsCompat.h"

class UICheckBox;
class UISourceCombo;

void ApplySavedAudioSettings();
bool IsOptionFogEnabled();

class UIOptionWnd : public UIFrameWnd {
public:
    bool UsesHandCursor(int x, int y) const override;
    struct DisplayButton {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
        bool visible = true;
        std::string label;
    };

    struct DisplayToggle {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
        bool checked = false;
        std::string label;
    };

    struct DisplaySlider {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
        int value = 0;
        int minValue = 0;
        int maxValue = 127;
        std::string label;
        std::string valueText;
    };

    struct DisplayGraphicsRow {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
        int prevX = 0;
        int prevY = 0;
        int prevWidth = 0;
        int prevHeight = 0;
        int nextX = 0;
        int nextY = 0;
        int nextWidth = 0;
        int nextHeight = 0;
        std::string section;
        std::string prevLabel;
        std::string nextLabel;
        std::string label;
        std::string value;
    };

    struct DisplayKeybinding {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
        int barIndex = 0;
        int column = 0;
        bool capturing = false;
        std::string label;
        std::string value;
    };

    struct DisplayTab {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
        bool active = false;
        std::string label;
    };

    struct DisplayData {
        bool collapsed = false;
        int activeTab = 0;
        int keybindingBar = 0;
        int graphicsPage = 0;
        bool vulkan = false;
        std::string graphicsHelp;
        int contentX = 0;
        int contentY = 0;
        int contentWidth = 0;
        int contentHeight = 0;
        std::vector<DisplayButton> systemButtons;
        DisplayButton restartButton;
        DisplayButton applyButton;
        std::vector<DisplayTab> tabs;
        std::vector<DisplayToggle> toggles;
        std::vector<DisplaySlider> sliders;
        std::vector<DisplayGraphicsRow> graphicsRows;
        std::vector<DisplayKeybinding> keybindings;
    };

    UIOptionWnd();
    ~UIOptionWnd() override;

    void OnCreate(int cx, int cy) override;
    void OnDraw() override;
    void SetShow(int show) override;
    void OnLBtnDown(int x, int y) override;
    void OnMouseMove(int x, int y) override;
    void OnLBtnUp(int x, int y) override;
    void OnLBtnDblClk(int x, int y) override;
    void Move(int x, int y) override;
    msgresult_t SendMsg(UIWindow* sender, int msg, msgparam_t wparam, msgparam_t lparam, msgparam_t extra) override;
    void OnKeyDown(int virtualKey) override;
    bool IsCapturingShortcutKeyBinding() const { return m_captureShortcutBinding >= 0; }
    bool CaptureShortcutKey(int virtualKey, bool isAltDown, bool isCtrlDown, bool isShiftDown);
    bool GetDisplayDataForQt(DisplayData* outData) const;
    UISourceCombo* GetSkinCombo() const { return m_skinCombo; }

private:
    RECT GetSkinFieldRect(int rowIndex) const;
    void OpenSkinCombo(int rowIndex);
    UISourceCombo* m_skinCombo = nullptr;
    enum TabId {
        TabId_Game = 0,
        TabId_Graphics,
        TabId_Audio,
        TabId_Keybindings,
        TabId_Count,
    };

    enum DragMode {
        DragMode_None = 0,
        DragMode_Window,
        DragMode_BgmSlider,
        DragMode_SoundSlider,
        DragMode_GuiScaleSlider,
        DragMode_BuffScaleSlider,
    };

    enum GraphicsRowId {
        GraphicsRow_Resolution = 0,
        GraphicsRow_Renderer,
        GraphicsRow_WindowMode,
        GraphicsRow_AntiAliasing,
        GraphicsRow_TextureUpscale,
        GraphicsRow_TextureUpscaleAlgorithm,
        GraphicsRow_AnisotropicFiltering,
        GraphicsRow_VerticalSync,
        GraphicsRow_FrameLimit,
        GraphicsRow_RenderScale,
        GraphicsRow_SpriteFiltering,
        GraphicsRow_Ssao,
        GraphicsRow_ConfusionWaves,
        GraphicsRow_GroundPromptSkin,
        // Keep this contiguous block in graphicsControls order.
        GraphicsRow_MapUpscale, GraphicsRow_MapAlgorithm, GraphicsRow_Mipmaps,
        GraphicsRow_Sharpness, GraphicsRow_Sharpening, GraphicsRow_AoQuality,
        GraphicsRow_AoStrength, GraphicsRow_FogStrength, GraphicsRow_Opacity,
        GraphicsRow_Shadows, GraphicsRow_Bloom, GraphicsRow_Gamma,
        GraphicsRow_Contrast, GraphicsRow_Vibrancy, GraphicsRow_DamageNumberTheme,
    };

    struct ResolutionEntry {
        int width;
        int height;
    };

    void EnsureResources();
    void ClearResources();
    void LoadSettings();
    void RefreshSourceControls();
    void SaveSettings() const;
    void ApplyAudioSettings() const;
    void LayoutControls();
    void SetCollapsed(bool collapsed);
    void ResetToDefaultPlacement();
    int SliderValueFromMouseX(int mouseX) const;
    RECT GetTitleBarRect() const;
    RECT GetBodyRect() const;
    RECT GetBaseButtonRect() const;
    RECT GetMiniButtonRect() const;
    RECT GetCloseButtonRect() const;
    RECT GetTabRect(int tabIndex) const;
    RECT GetShortcutBindingRect(int slotIndex) const;
    RECT GetKeybindingBarRect(int barIndex) const;
    RECT GetContentRect() const;
    RECT GetRowRect(int rowIndex) const;
    RECT GetRowPrevButtonRect(int rowIndex) const;
    RECT GetRowNextButtonRect(int rowIndex) const;
    RECT GetRestartButtonRect() const;
    RECT GetApplyButtonRect() const;
    RECT GetBgmSliderRect() const;
    RECT GetSoundSliderRect() const;
    RECT GetGuiScaleSliderRect() const;
    RECT GetBuffScaleSliderRect() const;
    RECT GetAudioToggleRect(int toggleIndex) const;
    RECT GetGameToggleRect(int toggleIndex) const;
    RECT GetFogToggleRect() const;
    RECT GetSliderKnobRect(const RECT& sliderRect, int value, int minValue, int maxValue) const;
    void DrawSlider(HDC hdc,
        const RECT& sliderRect,
        int value,
        int minValue,
        int maxValue,
        const char* label,
        const char* valueText = nullptr) const;
    void DrawHeaderButton(HDC hdc, const RECT& rect, const char* text) const;
    void DrawTabButton(HDC hdc, const RECT& rect, const char* text, bool active) const;
    void DrawSettingRow(HDC hdc, int rowIndex, const char* label, const std::string& value, bool opensMenu) const;
    void RefreshResolutionEntries();
    int FindResolutionIndex(int width, int height) const;
    std::vector<GraphicsRowId> GetVisibleGraphicsRows() const;
    std::vector<RenderBackendType> GetSupportedRenderBackends() const;
    std::vector<WindowMode> GetSupportedWindowModes() const;
    std::vector<int> GetSupportedAnisotropicLevels() const;
    std::vector<AntiAliasingMode> GetSupportedAntiAliasingModes() const;
    RenderBackendType NormalizeSelectedBackend(RenderBackendType backend) const;
    bool HasPendingGraphicsRestart() const;
    void PromptForGraphicsRestart();
    void CycleGraphicsSetting(GraphicsRowId rowId, int direction);
    std::string GetGraphicsRowValue(GraphicsRowId rowId) const;
    void SaveGraphicsPreferences() const;
    void ApplyFogSetting() const;
    bool HasPendingUiScaleApply() const;
    void ApplyPendingUiScale();
    void DiscardPendingUiScale();
    bool HandleQtToggleClick(int x, int y);

    bool m_controlsCreated;
    bool m_assetsProbed;
    shopui::BitmapPixels m_frameBitmap;
    std::string m_frameBitmapPath;
    shopui::BitmapPixels m_bodyBitmap;
    std::string m_bodyBitmapPath;
    UICheckBox* m_bgmOnCheckBox;
    UICheckBox* m_soundOnCheckBox;
    UICheckBox* m_noCtrlCheckBox;
    UICheckBox* m_attackSnapCheckBox;
    UICheckBox* m_skillSnapCheckBox;
    UICheckBox* m_itemSnapCheckBox;
    UICheckBox* m_noShiftCheckBox;
    UICheckBox* m_fogCheckBox;
    int m_orgHeight;
    int m_bgmVolume;
    int m_soundVolume;
    int m_bgmEnabled;
    int m_soundEnabled;
    int m_noCtrl;
    int m_fogEnabled;
    int m_guiScalePercent;
    int m_appliedGuiScalePercent;
    int m_buffScalePercent;
    int m_collapsed;
    int m_activeTab;
    int m_captureShortcutBinding;
    int m_keybindingBar = 0;
    int m_dragMode;
    int m_dragAnchorX;
    int m_dragAnchorY;
    int m_dragWindowStartX;
    int m_dragWindowStartY;
    int m_graphicsPage = 0;
    int m_graphicsHover = -1;
    GraphicsSettings m_graphicsSettings;
    GraphicsSettings m_appliedGraphicsSettings;
    RenderBackendType m_selectedRenderBackend;
    std::string m_groundPromptSkin;
    RenderBackendType m_appliedRenderBackend;
    std::vector<ResolutionEntry> m_resolutionEntries;
};
