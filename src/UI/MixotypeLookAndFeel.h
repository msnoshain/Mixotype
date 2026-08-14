#pragma once
#include <JuceHeader.h>

// Mixotype dark theme — the JUCE mapping of docs/UiDesign.md.
//
// Design tokens are centralised here (UiDesign.md §2 colours / §3 fonts / §4
// spacing & grid / §6 layout sizes); all widget drawing is reimplemented
// below per UiDesign.md §5. Components must never hard-code styles — always
// reference the constants of this class.
//
// The theme colour is accentColour: change this one spot to restyle the whole
// app; accentHover / accentMuted are derived from it (§2.2 "auxiliary colours
// can be computed").
class MixotypeLookAndFeel : public juce::LookAndFeel_V4
{
public:
    MixotypeLookAndFeel();

    // ---- UiDesign.md §2.1 base palette ----
    static const juce::Colour backgroundColour; // --bg-base      #121218 window background
    static const juce::Colour panelColour;      // --bg-panel     #1A1A24 panel background (track list / mixer / plugin browser)
    static const juce::Colour surfaceColour;    // --bg-surface   #22222E widget base (button at rest / text editor / ComboBox)
    static const juce::Colour elevatedColour;   // --bg-elevated  #2A2A38 popups (dialogs / drop-down menus)
    static const juce::Colour hoverColour;      // --bg-hover     #303040 hover-state background
    static const juce::Colour activeColour;     // --bg-active    #38384A pressed/selected background

    // ---- UiDesign.md §2.2 theme colour (editable; change only here to retheme) ----
    static const juce::Colour accentColour;     // --accent #6C5CE7 primary accent

    // ---- UiDesign.md §2.3 functional state colours (semantic: red = mute, yellow = solo, orange = bypass) ----
    static const juce::Colour stateSuccess;     // --state-success #00C853
    static const juce::Colour stateWarning;     // --state-warning #FFB300
    static const juce::Colour stateError;       // --state-error   #FF5252
    static const juce::Colour stateSolo;        // --state-solo    #FFD740
    static const juce::Colour stateBypass;      // --state-bypass  #FF8A65

    // Level-meter gradient (UiDesign.md §8.2): each LED's colour interpolates
    // between the blue low end (-60 dBFS, meter bottom) and the red high end
    // (0 dBFS, meter top). meterHighColour shares --state-error's value.
    static const juce::Colour meterLowColour;    // --meter-low    #3D7BFF blue (low level)
    static const juce::Colour meterHighColour;   // --meter-high   #FF5252 red (high level)
    static const juce::Colour meterLedOffColour; // unlit LED segment (--bg-surface darkened)

    // ---- UiDesign.md §2.4 text hierarchy ----
    static const juce::Colour textColour;       // --text-primary   #E8E8F0 primary text
    static const juce::Colour textSecondary;    // --text-secondary #9898AC secondary text
    static const juce::Colour textTertiary;     // --text-tertiary  #606078 disabled state / placeholder

    // ---- UiDesign.md §2.5 borders & dividers ----
    static const juce::Colour borderSubtle;     // --border-subtle #2A2A3A inner panel dividers
    static const juce::Colour borderColour;     // --border-default #363648 widget borders
    static const juce::Colour dividerColour;    // --divider       #282838 section divider (1px)

    // Transport bar background: panel colour slightly brightened (to set it apart from the
    // main area; UiDesign.md §6.9)
    static const juce::Colour transportBarColour;

    // Accent-derived colours (computed; track accentColour)
    static juce::Colour accentHover() { return accentColour.brighter(0.08f); } // --accent-hover
    static juce::Colour accentMuted(float alpha = 0.25f) { return accentColour.withAlpha(alpha); } // --accent-muted
    static juce::Colour textOnAccent() { return juce::Colours::white; }       // --text-on-accent

    // Selected mixer strip background (UiDesign.md §8.2): the panel colour
    // brightened with a faint accent tint, so the selected channel reads
    // brighter than its neighbours (same accent-derived selection language
    // as the track list's accent-muted row fill).
    static juce::Colour selectedStripColour() { return panelColour.interpolatedWith(accentColour, 0.07f); }

    // Selected track-type icon slot background in the track list (UiDesign.md
    // §7.5): the recessed square keeps its surface base and groove — just a
    // hint of accent light, derived from accentColour like
    // selectedStripColour (the glyph itself carries the glow, painted by the
    // row).
    static juce::Colour selectedTypeIconBackground() { return surfaceColour.interpolatedWith(accentColour, 0.08f); }

    // Backwards-compatible alias: fader/slider track background = --bg-surface (UiDesign.md §5.4)
    static const juce::Colour faderTrackColour;

    // Mixer volume fader (UiDesign.md §8.2): full-brightness white/primary
    // glared on the dark panel, so the line and thumb are dimmed variants —
    // clearly visible, but reading as quiet hardware next to the meter. The
    // thumb is solid (a dimmed primary interpolated toward the panel), not
    // translucent — translucency would show the meter through the cap.
    static const juce::Colour faderLineColour;  // dim white track line
    static const juce::Colour faderThumbColour; // solid dimmed primary thumb fill

    // ---- UiDesign.md §3 font system ----
    // Global font sizes: seven steps (13/14/15/16/18/20/40px; UiDesign.md §3.2)
    static constexpr float fontXs = 13.0f;   // --text-xs  smallest auxiliary text (level scale)
    static constexpr float fontSm = 14.0f;   // --text-sm  labels inside controls
    static constexpr float fontBase = 15.0f; // --text-base primary text
    static constexpr float fontMd = 16.0f;   // --text-md  secondary titles / track names; form-page text (UiDesign.md §8.8)
    static constexpr float fontLg = 18.0f;   // --text-lg  important values (position/BPM)
    static constexpr float fontXl = 20.0f;   // --text-xl  panel titles
    static constexpr float fontTitle = 40.0f; // --text-title welcome-page headline (UiDesign.md §8.7)
    // Backwards-compatible aliases (semantics per UiDesign.md §3.2: in-control labels / panel titles / numeric displays)
    static constexpr float smallFontSize = fontXs;
    static constexpr float labelFontSize = fontSm;
    static constexpr float headerFontSize = fontLg;

    // Font-family helpers: the whole UI uses the font MiSans (Beijing Xiaomi Mobile Software
    // Co., free for commercial use, see src/ThirdParty/Fonts/MiSans-LICENSE.txt) — a modern
    // gothic (sans-serif) face designed for screen UI, crisp for both CJK and Latin text,
    // with tabular digits (BPM/position/time-scale values stay column-aligned).
    // The fonts ship as resource files in the run directory (copied next to the exe by a CMake
    // POST_BUILD step at build time, not embedded); when missing, fall back to system fonts
    // (getUiTypeface returns null and monoFont/uiFont use system faces).
    static juce::Font monoFont(float size, int styleFlags = juce::Font::plain);
    static juce::Font uiFont(float size, int styleFlags = juce::Font::plain);
    // Lazily loads the bundled fonts (Regular/Bold weights; parsed and cached on first call).
    // Returns nullptr when the font data is missing; the caller then falls back to a system font.
    static juce::Typeface::Ptr getUiTypeface(bool bold);

    // ---- product icon (src/Assets/logo.png) ----
    // The icon ships as a resource file next to the exe (copied at build time by a CMake
    // POST_BUILD step — the same delivery model as the fonts); decoded lazily on first use
    // and cached. Used for the ChromeWindow title bar and the welcome page. The exe's own
    // app icon (taskbar / native title bar) comes from the platform icon generated from the
    // same PNG (CMakeLists.txt ICON_BIG), not from this copy. Callers must tolerate an
    // invalid (empty) image when the file is missing.
    static const juce::Image& getAppIcon();

    // Pre-scaled variant for drawing: returns the icon rescaled (in progressive
    // halving steps, then a high-quality final pass — the same scheme the CMake
    // icon builder uses) to the given square size, cached per size. Drawing a
    // 1024×1024 PNG at 18/105px through the renderer's own downscaling produces
    // visible jaggies; a cached 1:1 bitmap avoids re-sampling on every paint.
    // Callers must tolerate an invalid (empty) image when the file is missing.
    // Message-thread only (UI drawing), so the cache needs no locking.
    static const juce::Image& getAppIcon(int size);

    // ---- UiDesign.md §4 spacing & grid (base unit 4px) ----
    static constexpr int space1 = 4;   // --space-1 minimum inset within a control
    static constexpr int space2 = 8;   // --space-2 spacing within a control group
    static constexpr int space3 = 12;  // --space-3 spacing between related control groups
    static constexpr int space4 = 16;  // --space-4 padding inside a section
    static constexpr int space5 = 20;  // --space-5 padding inside a panel
    static constexpr int space6 = 24;  // --space-6 spacing between panels
    static constexpr int space8 = 32;  // --space-8 spacing between major sections

    // Corner radii (§4.3)
    static constexpr float radiusSm = 2.0f; // scrollbar thumb, small labels
    static constexpr float radiusMd = 3.0f; // buttons, text editors, ComboBox
    static constexpr float radiusLg = 4.0f; // panels, dialogs
    static constexpr float radiusXl = 6.0f; // large panels, cards
    // Backwards-compatible alias: uniform 3px subtle radius
    static constexpr float cornerRadius = radiusMd;

    // Control sizes (§5.4 sliders)
    static constexpr float sliderTrackWidth = 4.0f; // track width
    static constexpr float sliderThumbSize = 12.0f; // thumb 12×12

    // Mixer volume fader (UiDesign.md §8.2): the track is
    // a thin dim white line (no accent fill while dragging) and the thumb
    // is tall/narrow with real-fader proportions.
    static constexpr float faderLineWidth = 2.0f;
    static constexpr float faderThumbWidth = 14.0f;
    static constexpr float faderThumbHeight = 20.0f;
    // Fixed-width level-meter column LEFT of the fader (same height as the
    // fader area; UiDesign.md §6.6). The gap keeps breathing room between
    // the strip's left edge and the meter. The meter is a vertical LED strip:
    // equal-height segments (mixerMeterLedHeight) with a gap between them
    // (mixerMeterLedGap); the segment count adapts to the bar height.
    static constexpr int mixerMeterWidth = 12;
    static constexpr int mixerMeterLeftGap = 6;
    static constexpr int mixerMeterLedHeight = 4;
    static constexpr int mixerMeterLedGap = 1;
    // Gradient curve exponent: the blue→red hue progress is compressed
    // towards the top, so blue dominates the low/mid range and red appears
    // only near 0 dBFS (t = (i/(n-1))^mixerMeterGradientPower, UiDesign.md
    // §8.2). With the dB scale's reference points (-6 dB at 0.90 from the
    // bottom), 3.0 turns the strip red only from roughly -6 dBFS up.
    static constexpr float mixerMeterGradientPower = 3.0f;
    // Fader/meter dB scale (UiDesign.md §8.2): a mark closer to the previous
    // kept mark than these pixel gaps is hidden — both scales carry 12px
    // labels (~16px tall), so a smaller gap would overlap adjacent labels.
    // The travel adapts the shown set: short travel keeps only the
    // spread-out values (0/-12/-24), tall travel shows all five.
    static constexpr float faderScaleMinGap = 16.0f; // labels
    static constexpr float meterScaleMinGap = 16.0f; // labels

    // Track-type icon (UiDesign.md §7.5): 16px square glyph above the mixer
    // strips' name bars (16px also makes the strip's icon row height, §6.6).
    // The track list uses a larger 20px glyph on a recessed square instead
    // (TrackPanel::TrackRow::typeIconSize, §6.4).
    static constexpr int trackTypeIconSize = 16;

    // ---- UiDesign.md §6 resize & layout rules ----
    static constexpr int menuBarHeight = 28;        // --menu-bar-h fixed 28px
    static constexpr int toolBarHeight = 36;        // --tool-bar-h fixed 36px top toolbar (controls 24px tall with 6px top/bottom padding, see UiDesign.md §6.8)
    static constexpr int transportBarHeight = 52;   // --transport-bar-h fixed 52px transport bar (square play button 32px with 10px top/bottom padding)
    static constexpr int trackPanelWidth = 220;     // --track-panel-w fixed 220px (widened to fit row content after the font size increase, §10 change log #14)
    static constexpr int pluginBrowserWidth = 300;  // --plugin-browser-w default 300px (draggable 180-500)
    static constexpr int rulerHeight = 30;          // --ruler-h fixed 30px ruler
    static constexpr int scrollbarThickness = 14;   // --scrollbar-thickness 14px scrollbar
    static constexpr int zoomStripHeight = 28;      // --zoom-strip-h 28px zoom strip at the bottom
    static constexpr int heightStripWidth = 28;     // --height-strip-w 28px height strip on the right

    // ---- widget drawing (§5, §8 implementation mapping) ----
    void drawButtonBackground(juce::Graphics& g, juce::Button& button,
                              const juce::Colour& backgroundColour,
                              bool shouldDrawButtonAsHighlighted,
                              bool shouldDrawButtonAsDown) override;
    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                          bool shouldDrawButtonAsHighlighted,
                          bool shouldDrawButtonAsDown) override;
    void drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown,
                      int buttonX, int buttonY, int buttonW, int buttonH,
                      juce::ComboBox& box) override;
    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override; // monospace 15px (track names may contain CJK)
    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float minSliderPos, float maxSliderPos,
                          const juce::Slider::SliderStyle style, juce::Slider& slider) override;
    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPosProportional, float rotaryStartAngle,
                          float rotaryEndAngle, juce::Slider& slider) override;
    // TreeView disclosure triangle (UiDesign.md §7.2): a compact 6×6 filled
    // triangle in the secondary colour — the default V4 arrow scales to the
    // whole indent box (10×12 at the 14px indent / 24px row) and reads
    // oversized.
    void drawTreeviewPlusMinusBox(juce::Graphics&, const juce::Rectangle<float>& area,
                                  juce::Colour backgroundColour, bool isItemOpen,
                                  bool isMouseOver) override;
    void drawLevelMeter(juce::Graphics& g, int width, int height, float level) override; // input meter (UiDesign.md §8.4)
    void drawProgressBar(juce::Graphics&, juce::ProgressBar&, int width, int height,
                         double progress, const juce::String& textToShow) override; // §5.13d progress dialogs
    bool areScrollbarButtonsVisible() override;
    int getMinimumScrollbarThumbSize(juce::ScrollBar&) override;
    void drawScrollbar(juce::Graphics& g, juce::ScrollBar& scrollbar,
                       int x, int y, int width, int height,
                       bool isScrollbarVertical, int thumbStartPosition, int thumbSize,
                       bool isMouseOver, bool isMouseDown) override;

    // Menu bar (prototype .menu-bar: 28px panel background + 1px bottom divider; items in
    // monospace 13px secondary colour)
    void drawMenuBarBackground(juce::Graphics&, int width, int height,
                               bool isMouseOverBar, juce::MenuBarComponent&) override;
    void drawMenuBarItem(juce::Graphics&, int width, int height, int itemIndex,
                         const juce::String& itemText, bool isMouseOverItem,
                         bool isMenuOpen, bool isMouseOverBar, juce::MenuBarComponent&) override;
    int getDefaultMenuBarHeight() override;
    int getMenuBarItemWidth(juce::MenuBarComponent&, int itemIndex, const juce::String& itemText) override;
    juce::Font getMenuBarFont(juce::MenuBarComponent&, int itemIndex, const juce::String& itemText) override;

    // Toolbar (juce::Toolbar system, §6.8): paintToolbarBackground is pure virtual and must
    // be overridden — panel background + 1px bottom divider (same structure as the menu bar,
    // spec §6.8); button-type modules never paint their own background (modules contain their
    // own controls, which draw their own state backgrounds).
    void paintToolbarBackground(juce::Graphics& g, int width, int height,
                                juce::Toolbar& toolbar) override;
    void paintToolbarButtonBackground(juce::Graphics& g, int width, int height,
                                      bool isMouseOver, bool isMouseDown,
                                      juce::ToolbarItemComponent& component) override;

    // Button/popup fonts (monospace system, §3)
    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override;
    juce::Font getPopupMenuFont() override;
    // Button text must never be squeezed or shrunk to fit (UiDesign.md §8.8):
    // over-wide texts are truncated with an ellipsis instead (LookAndFeel_V2
    // lets the text compress down to 70% to fit narrow buttons).
    void drawButtonText(juce::Graphics& g, juce::TextButton& button,
                        bool shouldDrawButtonAsHighlighted,
                        bool shouldDrawButtonAsDown) override;

    // ---- custom window title bar (ChromeWindowBase family, §5.13) ----
    // The custom-chrome windows (ChromeWindow with the product icon via
    // DocumentWindow::setIcon; PluginWindow without — no setIcon, so the icon
    // is skipped and the brand wordmark + window name remain) go through these
    // two entry points: the former paints the title bar (panel colour + 1px
    // bottom divider + the product icon + bold accent-coloured "Mixotype"
    // brand text on the left + the window name), the latter provides the
    // styled close button (square hover highlight + X icon). All other windows
    // in the app (main window / splash / dialogs) use the native title bar and
    // never hit these two paints.
    void drawDocumentWindowTitleBar(juce::DocumentWindow&, juce::Graphics&, int w, int h,
                                    int titleSpaceX, int titleSpaceW,
                                    const juce::Image* icon,
                                    bool drawTitleTextOnLeft) override;

    // CallOutBox popup surface (UiDesign.md §2.1 --bg-elevated): the default
    // V4 colour scheme's light widgetBackground would paint a light box
    // around the dark content. Used by the plugin browser, the automation
    // param picker and the send control popup (§5.9).
    void drawCallOutBoxBackground(juce::CallOutBox& box, juce::Graphics& g,
                                  const juce::Path& path, juce::Image& cachedImage) override;
    juce::Button* createDocumentWindowButton(int buttonType) override;

    // Title-bar close button: square, transparent at rest (X in the secondary colour), with a
    // `--state-error` red background + white X on hover/press (closing is a destructive action,
    // §5.13). Flush against the title bar's right and bottom edges, no rounded corners.
    // The button is not disabled with the window's active state (JUCE misjudges the window as
    // inactive while a plugin host's native child window holds focus, see
    // ChromeWindowBase::activeWindowStatusChanged).
    class ChromeCloseButton : public juce::Button
    {
    public:
        ChromeCloseButton();
        void paintButton(juce::Graphics&, bool isMouseOverButton, bool isButtonDown) override;
    };

    // Title-bar maximise/restore button: square, transparent at rest (outline
    // icon in the secondary colour), `--bg-hover` background + primary-colour
    // icon on hover/press (non-destructive — unlike the close button, no red).
    // The icon toggles between the maximise square and the restore
    // double-square with the window's fullscreen state (the window's resized()
    // feeds the button's toggle state from isFullScreen()).
    class ChromeMaxButton : public juce::Button
    {
    public:
        ChromeMaxButton();
        void paintButton(juce::Graphics&, bool isMouseOverButton, bool isButtonDown) override;
    };

};
