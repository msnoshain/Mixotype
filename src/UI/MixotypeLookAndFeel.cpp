#include "MixotypeLookAndFeel.h"
#include "../Utils/AppLogger.h"

#include <map>

// ---- colour tokens (UiDesign.md §2) ----
const juce::Colour MixotypeLookAndFeel::backgroundColour(0xFF121218); // --bg-base
const juce::Colour MixotypeLookAndFeel::panelColour(0xFF1A1A24);      // --bg-panel
const juce::Colour MixotypeLookAndFeel::surfaceColour(0xFF22222E);    // --bg-surface
const juce::Colour MixotypeLookAndFeel::elevatedColour(0xFF2A2A38);   // --bg-elevated
const juce::Colour MixotypeLookAndFeel::hoverColour(0xFF303040);      // --bg-hover
const juce::Colour MixotypeLookAndFeel::activeColour(0xFF38384A);     // --bg-active
const juce::Colour MixotypeLookAndFeel::accentColour(0xFF6C5CE7);     // --accent (theme colour; editable)
const juce::Colour MixotypeLookAndFeel::stateSuccess(0xFF00C853);     // --state-success
const juce::Colour MixotypeLookAndFeel::stateWarning(0xFFFFB300);     // --state-warning
const juce::Colour MixotypeLookAndFeel::stateError(0xFFFF5252);       // --state-error
const juce::Colour MixotypeLookAndFeel::stateSolo(0xFFFFD740);        // --state-solo
const juce::Colour MixotypeLookAndFeel::stateBypass(0xFFFF8A65);      // --state-bypass
const juce::Colour MixotypeLookAndFeel::meterLowColour(0xFF3D7BFF);   // --meter-low (blue, low level)
const juce::Colour MixotypeLookAndFeel::meterHighColour(0xFFFF5252);  // --meter-high (red, high level, same value as --state-error)
// Unlit meter LED: surface colour darkened (must be defined after surfaceColour)
const juce::Colour MixotypeLookAndFeel::meterLedOffColour = surfaceColour.darker(0.2f);
const juce::Colour MixotypeLookAndFeel::textColour(0xFFE8E8F0);       // --text-primary
const juce::Colour MixotypeLookAndFeel::textSecondary(0xFF9898AC);    // --text-secondary
const juce::Colour MixotypeLookAndFeel::textTertiary(0xFF606078);     // --text-tertiary
const juce::Colour MixotypeLookAndFeel::borderSubtle(0xFF2A2A3A);     // --border-subtle
const juce::Colour MixotypeLookAndFeel::borderColour(0xFF363648);     // --border-default
const juce::Colour MixotypeLookAndFeel::dividerColour(0xFF282838);    // --divider
// Transport bar background: panel colour slightly brightened (must be defined after
// panelColour due to static initialisation order)
const juce::Colour MixotypeLookAndFeel::transportBarColour = panelColour.brighter(0.08f);
const juce::Colour MixotypeLookAndFeel::faderTrackColour = surfaceColour; // fader track = --bg-surface
// Mixer fader line/thumb (UiDesign.md §8.2): white and primary dimmed — full
// brightness glared on the dark panel (must be defined after textColour and
// panelColour). The thumb is a SOLID dimmed primary (interpolated toward the
// panel), not a translucent overlay — translucency would show the meter
// through the cap.
const juce::Colour MixotypeLookAndFeel::faderLineColour = juce::Colours::white.withAlpha(0.45f);
const juce::Colour MixotypeLookAndFeel::faderThumbColour = textColour.interpolatedWith(panelColour, 0.25f);

namespace
{
    // Typeface cache for the fonts (lazy: read and parsed from the font files in the exe
    // directory on first use)
    juce::Typeface::Ptr misansRegular;
    juce::Typeface::Ptr misansBold;

    // Cached product icon (lazy: decoded from the embedded binary data on first use)
    juce::Image appIcon;

    // Pre-scaled icon variants, one per requested size (see getAppIcon(int));
    // message-thread only, so no locking needed.
    std::map<int, juce::Image> scaledAppIcons;

    // Checkbox style (UiDesign.md §5.2b) for toggles opted in by naming
    // themselves "CheckBox" (see drawToggleButton): a 14×14 rounded box with
    // a check mark and a left-aligned label, instead of the semantic M/S chip.
    // Off: surface fill + default border; on: accent fill + white check.
    void drawCheckBox(juce::Graphics& g, const juce::ToggleButton& button)
    {
        const auto bounds = button.getLocalBounds();
        const auto box = juce::Rectangle<int>(0, (bounds.getHeight() - 14) / 2, 14, 14);

        g.setColour(button.getToggleState() ? MixotypeLookAndFeel::accentColour
                                            : MixotypeLookAndFeel::surfaceColour);
        g.fillRoundedRectangle(box.toFloat(), MixotypeLookAndFeel::radiusMd);
        g.setColour(MixotypeLookAndFeel::borderColour);
        g.drawRoundedRectangle(box.toFloat().reduced(0.5f), MixotypeLookAndFeel::radiusMd, 1.0f);

        if (button.getToggleState())
        {
            // White two-segment check mark inside the box
            juce::Path check;
            check.startNewSubPath((float) box.getX() + 3.0f, (float) box.getCentreY());
            check.lineTo((float) box.getX() + 6.0f, (float) box.getBottom() - 3.0f);
            check.lineTo((float) box.getRight() - 3.0f, (float) box.getY() + 3.0f);
            g.setColour(MixotypeLookAndFeel::textOnAccent());
            g.strokePath(check, juce::PathStrokeType(1.8f));
        }

        g.setColour(button.getToggleState() ? MixotypeLookAndFeel::textColour
                                            : MixotypeLookAndFeel::textSecondary);
        g.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontMd)); // form-page text (§8.8)
        g.drawText(button.getButtonText(), box.getRight() + 8, 0,
                   bounds.getWidth() - box.getRight() - 8, bounds.getHeight(),
                   juce::Justification::centredLeft);
    }
}

const juce::Image& MixotypeLookAndFeel::getAppIcon()
{
    if (appIcon.isNull())
    {
        // The icon ships as a resource file next to the exe (copied at build time by a
        // CMake POST_BUILD step, keeping the exe small — the same delivery model as the
        // fonts). Loaded once and cached; if the file is missing, the image stays empty
        // and callers draw nothing (logged once).
        const auto exeDir = juce::File::getSpecialLocation(
                                juce::File::SpecialLocationType::hostApplicationPath)
                                .getParentDirectory();
        const auto iconFile = exeDir.getChildFile("logo.png");
        if (iconFile.existsAsFile())
            appIcon = juce::ImageCache::getFromFile(iconFile);
        else
        {
            static bool logged = false; // log only once to avoid log spam
            if (! logged)
            {
                logged = true;
                MIXO_LOG("图标文件缺失，跳过绘制: " << iconFile.getFullPathName());
            }
        }
    }
    return appIcon;
}

const juce::Image& MixotypeLookAndFeel::getAppIcon(int size)
{
    if (size <= 0)
        return getAppIcon();

    auto& cached = scaledAppIcons[size];
    if (cached.isNull())
    {
        const auto& src = getAppIcon();
        if (src.isValid())
        {
            // Scale down in halving steps (area-average box filter — no aliasing
            // at each step), then finish with a high-quality (bicubic) pass at the
            // target size. A single direct 1024→18/105px downscale leaves jaggies;
            // the result is cached so painting is a 1:1 blit.
            juce::Image im = src;
            while (im.getWidth() > 2 * size)
            {
                const int half = juce::jmax(size, im.getWidth() / 2);
                im = im.rescaled(half, half, juce::Graphics::mediumResamplingQuality);
            }
            cached = im.rescaled(size, size, juce::Graphics::highResamplingQuality);
        }
    }
    return cached;
}

juce::Typeface::Ptr MixotypeLookAndFeel::getUiTypeface(bool bold)
{
    auto& cached = bold ? misansBold : misansRegular;
    if (cached == nullptr)
    {
        // The fonts live as resource files next to the exe (copied at build time by a CMake
        // POST_BUILD step, keeping the app portable; not embedded). If the file is missing or
        // cannot be read, keep the pointer null → monoFont/uiFont fall back to system fonts.
        const auto exeDir = juce::File::getSpecialLocation(
                                juce::File::SpecialLocationType::hostApplicationPath)
                                .getParentDirectory();
        const auto fontFile = exeDir.getChildFile(bold ? "MiSans-Bold.ttf" : "MiSans-Regular.ttf");
        juce::MemoryBlock data;
        if (fontFile.existsAsFile() && fontFile.loadFileAsData(data))
        {
            // createSystemTypefaceFor copies the data internally (see the JUCE header docs),
            // so the block can be released immediately
            cached = juce::Typeface::createSystemTypefaceFor(data.getData(), data.getSize());
        }
        else
        {
            static bool logged = false; // log only once to avoid log spam
            if (! logged)
            {
                logged = true;
                MIXO_LOG("字体文件缺失，回退系统字体: " << fontFile.getFullPathName());
            }
        }
    }
    return cached;
}

juce::Font MixotypeLookAndFeel::monoFont(float size, int styleFlags)
{
    const bool bold = (styleFlags & juce::Font::bold) != 0;
    if (auto typeface = getUiTypeface(bold))
        return juce::Font(juce::FontOptions(typeface).withHeight(size));
    // Fallback: platform-default monospace font (when the bundled font is missing)
    return juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), size, styleFlags));
}

juce::Font MixotypeLookAndFeel::uiFont(float size, int styleFlags)
{
    const bool bold = (styleFlags & juce::Font::bold) != 0;
    if (auto typeface = getUiTypeface(bold))
        return juce::Font(juce::FontOptions(typeface).withHeight(size));
    // Fallback: platform-default sans-serif font (when the bundled font is missing)
    return juce::Font(juce::FontOptions(size, styleFlags));
}

MixotypeLookAndFeel::MixotypeLookAndFeel()
{
    // Rendering: forbid horizontal text compression. JUCE's drawFittedText (the Label paint
    // path) squeezes the font horizontally to 70% by default when text exceeds the label
    // width — which shows up as "narrowed text in slots". Setting the default minimum
    // horizontal scale to 1.0 makes over-wide text render at its natural width with a clean
    // end truncation (standard DAW behaviour).
    juce::Font::setDefaultMinimumHorizontalScaleFactor(1.0f);

    // Global ColourId mapping (UiDesign.md §2.6 state mapping + §9.1 colour management)
    setColour(juce::DocumentWindow::backgroundColourId, backgroundColour);
    setColour(juce::ResizableWindow::backgroundColourId, backgroundColour);

    // Buttons: surface at rest / primary text / on-accent text when selected (§5.1)
    setColour(juce::TextButton::buttonColourId, surfaceColour);
    setColour(juce::TextButton::textColourOnId, textOnAccent());
    setColour(juce::TextButton::textColourOffId, textColour);
    setColour(juce::ToggleButton::textColourId, textSecondary);

    // Slider: primary value text; text box without border or background (the BPM value looks
    // like plain text, prototype .bpm-value)
    setColour(juce::Slider::textBoxTextColourId, textColour);
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour(juce::Label::textColourId, textColour);

    // Text editor (rename overlay, UiDesign.md §5.8): elevated background + normal border + accent border
    // when focused
    setColour(juce::TextEditor::backgroundColourId, surfaceColour);
    setColour(juce::TextEditor::textColourId, textColour);
    setColour(juce::TextEditor::outlineColourId, borderColour);
    setColour(juce::TextEditor::focusedOutlineColourId, accentColour);

    // ComboBox (§5.3): surface background + border; arrow in the secondary colour
    setColour(juce::ComboBox::textColourId, textColour);
    setColour(juce::ComboBox::arrowColourId, textSecondary);
    setColour(juce::ComboBox::backgroundColourId, surfaceColour);
    setColour(juce::ComboBox::outlineColourId, borderColour);

    // Toolbar (§6.8): panel background (paintToolbarBackground does the actual
    // drawing; the colour ID is there for built-in components like the
    // customisation dialog to look up). Module separators are drawn by
    // ToolbarModuleSeparator directly in --border-default (not via JUCE's
    // separatorBarId — that one is sub-pixel and barely visible).
    setColour(juce::Toolbar::backgroundColourId, panelColour);

    // Popups (§5.3 drop-down menus): elevated background, selected item accent-muted
    setColour(juce::PopupMenu::backgroundColourId, elevatedColour);
    setColour(juce::PopupMenu::textColourId, textColour);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, accentMuted());
    setColour(juce::PopupMenu::highlightedTextColourId, textColour);

    // Scrollbar thumb (§5.6: 12% alpha by default, adjusted per state during drawing)
    setColour(juce::ScrollBar::thumbColourId, textColour);

    // List/tree (plugin browser, automation parameter picker, delete-curve list)
    setColour(juce::ListBox::backgroundColourId, panelColour);
    setColour(juce::ListBox::textColourId, textColour);
    setColour(juce::TreeView::backgroundColourId, panelColour);
    setColour(juce::TreeView::selectedItemBackgroundColourId, accentMuted());

    // Tooltips
    setColour(juce::TooltipWindow::backgroundColourId, elevatedColour);
    setColour(juce::TooltipWindow::textColourId, textColour);
    setColour(juce::TooltipWindow::outlineColourId, borderColour);
}

//==============================================================================
// widget drawing (UiDesign.md §5)

void MixotypeLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button,
                                               const juce::Colour&, bool highlighted, bool down)
{
    // §5.1 state mapping: surface at rest / hover on hover / active when pressed /
    // accent when selected (toggle on)
    auto base = button.getToggleState() ? accentColour
               : down ? activeColour
               : highlighted ? hoverColour : surfaceColour;

    g.setColour(base);
    g.fillRoundedRectangle(button.getLocalBounds().toFloat(), cornerRadius);
    // Border --border-default (§8.4: 0.06 semi-transparent white); the border follows the
    // accent colour when selected
    g.setColour(button.getToggleState() ? accentColour : borderColour);
    g.drawRoundedRectangle(button.getLocalBounds().toFloat().reduced(0.5f, 0.5f), cornerRadius, 1.0f);
}

void MixotypeLookAndFeel::drawToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                                           bool highlighted, bool down)
{
    // Checkbox variant for form options (e.g. the new-project copy policy):
    // components opt in by naming themselves "CheckBox" (UiDesign.md §5.2b).
    if (button.getName() == "CheckBox")
    {
        drawCheckBox(g, button);
        return;
    }

    // §5.2 toggle buttons: surface + secondary-colour text when off; functional-colour
    // background + on-accent text when on. The functional colour is dispatched by button
    // semantics: M = mute red, S = solo yellow, anything else (Follow) = accent. (The
    // plugin-slot bypass is a LED dot — BypassDot, UiDesign.md §5.9.)
    auto bounds = button.getLocalBounds().reduced(2);
    const auto text = button.getButtonText();

    juce::Colour onColour = accentColour;
    if (text == "M")      onColour = stateError;
    else if (text == "S") onColour = stateSolo;

    auto base = button.getToggleState() ? onColour
               : down ? activeColour
               : highlighted ? hoverColour : surfaceColour;

    g.setColour(base);
    g.fillRoundedRectangle(bounds.toFloat(), cornerRadius);
    g.setColour(button.getToggleState() ? onColour : borderColour);
    g.drawRoundedRectangle(bounds.toFloat().reduced(0.5f), cornerRadius, 1.0f);

    // Text when on: on-accent (the solo-yellow background uses dark text for contrast,
    // prototype .ms-btn.solo-active)
    g.setColour(button.getToggleState()
                    ? (text == "S" ? juce::Colour(0xFF1A1A24) : textOnAccent())
                    : textSecondary);
    g.setFont(monoFont(smallFontSize, juce::Font::bold));

    // Draw the button's own text (M/S/B/Follow); fall back to ON/OFF when it does not fit
    if (text.isNotEmpty() && juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), text) <= bounds.getWidth())
        g.drawText(text, bounds, juce::Justification::centred);
    else
        g.drawText(button.getToggleState() ? "ON" : "OFF", bounds, juce::Justification::centred);
}

void MixotypeLookAndFeel::drawTreeviewPlusMinusBox(juce::Graphics& g,
                                                   const juce::Rectangle<float>& area,
                                                   juce::Colour, bool isItemOpen, bool isMouseOver)
{
    // Compact disclosure triangle (UiDesign.md §7.2): the default V4 arrow
    // scales to the whole indent box (10×12 at the 14px indent / 24px row)
    // and looks oversized, so draw a 6px filled triangle in the secondary
    // colour instead, pointing right when closed and down when open. Note
    // the y-axis grows downwards, so a down-pointing triangle has its apex
    // at y=1 (bottom) and its base along y=0 (top).
    juce::Path path;
    if (isItemOpen)
        path.addTriangle(0.0f, 0.0f, 0.5f, 1.0f, 1.0f, 0.0f); // apex at bottom: point down
    else
        path.addTriangle(0.0f, 0.0f, 1.0f, 0.5f, 0.0f, 1.0f); // point right

    const auto box = juce::Rectangle<float>(0.0f, 0.0f, 6.0f, 6.0f).withCentre(area.getCentre());
    g.setColour(isMouseOver ? textColour : textSecondary);
    g.fillPath(path, path.getTransformToScaleToFit(box, true));
}

void MixotypeLookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, bool,
                                       int, int, int, int, juce::ComboBox& box)
{
    // §5.3: surface background + --border-default border; a 6×4 chevron is drawn in the
    // 10px arrow zone on the right
    const juce::Rectangle<int> boxBounds(0, 0, width, height);

    g.setColour(box.findColour(juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle(boxBounds.toFloat(), cornerRadius);

    g.setColour(box.findColour(juce::ComboBox::outlineColourId));
    g.drawRoundedRectangle(boxBounds.toFloat().reduced(0.5f, 0.5f), cornerRadius, 1.0f);

    const juce::Rectangle<int> arrowZone(width - 14, 0, 10, height);
    juce::Path path;
    path.startNewSubPath((float) arrowZone.getX() + 2.0f, (float) arrowZone.getCentreY() - 2.0f);
    path.lineTo((float) arrowZone.getCentreX(), (float) arrowZone.getCentreY() + 2.0f);
    path.lineTo((float) arrowZone.getRight() - 2.0f, (float) arrowZone.getCentreY() - 2.0f);

    g.setColour(box.findColour(juce::ComboBox::arrowColourId).withAlpha(box.isEnabled() ? 0.9f : 0.2f));
    g.strokePath(path, juce::PathStrokeType(1.5f));
}

void MixotypeLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label)
{
    // Text keeps clear of the narrow arrow zone on the right (V4 reserves 30px; ~16px is
    // enough here)
    label.setBounds(1, 1, box.getWidth() - 16, box.getHeight() - 2);
    label.setFont(getComboBoxFont(box));
}

juce::Font MixotypeLookAndFeel::getComboBoxFont(juce::ComboBox&)
{
    // Drop-down text (track/parameter names, may contain CJK): monospace 15px (spec §5.3)
    return monoFont(fontBase);
}

void MixotypeLookAndFeel::drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                                           float sliderPos, float, float,
                                           const juce::Slider::SliderStyle style, juce::Slider& slider)
{
    // §5.4: 4px track (--bg-surface) + accent fill (0.9 alpha) + 12×12 square thumb
    // (primary)
    if (style != juce::Slider::LinearVertical && style != juce::Slider::LinearHorizontal)
        return;

    const bool vertical = (style == juce::Slider::LinearVertical);

    juce::Rectangle<float> track;
    if (vertical)
        track = juce::Rectangle<float>((float) x + (width - sliderTrackWidth) * 0.5f, (float) y,
                                       sliderTrackWidth, (float) height);
    else
        track = juce::Rectangle<float>((float) x, (float) y + (height - sliderTrackWidth) * 0.5f,
                                       (float) width, sliderTrackWidth);

    g.setColour(faderTrackColour);
    g.fillRoundedRectangle(track, 2.0f);

    // Fill runs from the minimum end to the current position: vertical faders grow upward
    // from the bottom; horizontal sliders from the left
    juce::Rectangle<float> accent = track;
    if (vertical)
        accent = accent.withTop(sliderPos);
    else
        accent = accent.withRight(sliderPos);

    g.setColour(accentColour.withAlpha(0.9f));
    g.fillRoundedRectangle(accent, 2.0f);

    // Thumb (§5.4: 12×12, 3px corner radius, primary fill)
    juce::Rectangle<float> thumb;
    if (vertical)
        thumb = juce::Rectangle<float>((float) x + (width - sliderThumbSize) * 0.5f,
                                       sliderPos - sliderThumbSize * 0.5f, sliderThumbSize, sliderThumbSize);
    else
        thumb = juce::Rectangle<float>(sliderPos - sliderThumbSize * 0.5f,
                                       (float) y + (height - sliderThumbSize) * 0.5f,
                                       sliderThumbSize, sliderThumbSize);

    g.setColour(textColour);
    g.fillRoundedRectangle(thumb, cornerRadius);
}

void MixotypeLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                                           float sliderPosProportional, float rotaryStartAngle,
                                           float rotaryEndAngle, juce::Slider& slider)
{
    // §5.5 knob: circular surface track + 3px accent arc + 2px primary pointer
    const auto bounds = juce::Rectangle<int>(x, y, width, height).toFloat().reduced(3);
    const auto centre = bounds.getCentre();
    const float radius = juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f;

    g.setColour(faderTrackColour);
    g.fillEllipse(bounds);

    const float angle = rotaryStartAngle + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);
    juce::Path arc;
    arc.addArc(centre.x - radius * 0.75f, centre.y - radius * 0.75f,
               radius * 1.5f, radius * 1.5f, rotaryStartAngle, angle, true);
    g.setColour(accentColour);
    g.strokePath(arc, juce::PathStrokeType(3.0f));

    g.setColour(textColour);
    g.drawLine(centre.x, centre.y, centre.x + radius * 0.6f * std::cos(angle),
               centre.y + radius * 0.6f * std::sin(angle), 2.0f);
}

void MixotypeLookAndFeel::drawLevelMeter(juce::Graphics& g, int width, int height, float level)
{
    // Audio-settings input meter (UiDesign.md §8.4): the JUCE default paints
    // an off-palette green gradient; this renders the design colours instead
    // (surface track + success-green fill, the §2.3 "ready" semantic).
    const auto bounds = juce::Rectangle<int>(0, 0, width, height).reduced(1).toFloat();
    g.setColour(surfaceColour);
    g.fillRoundedRectangle(bounds, radiusSm);

    const auto fillWidth = jlimit(0.0f, 1.0f, level) * bounds.getWidth();
    if (fillWidth > 0.5f)
    {
        g.setColour(stateSuccess);
        g.fillRoundedRectangle(bounds.withWidth(fillWidth), radiusSm);
    }
}

void MixotypeLookAndFeel::drawProgressBar(juce::Graphics& g, juce::ProgressBar&,
                                          int width, int height,
                                          double progress, const juce::String&)
{
    // Progress dialogs (UiDesign.md §5.13d): the JUCE default paints a
    // gradient outside the palette; this renders the design colours instead
    // (surface track + accent fill, the same fill idiom as the sliders §5.4).
    // Only the linear style is used; the text lives in the dialog's own label.
    const auto bounds = juce::Rectangle<float>(0.0f, 0.0f, (float) width, (float) height);
    g.setColour(surfaceColour);
    g.fillRoundedRectangle(bounds, radiusMd);

    const double clamped = jlimit(0.0, 1.0, progress);
    if (clamped > 0.0)
    {
        g.setColour(accentColour.withAlpha(0.9f));
        g.fillRoundedRectangle(bounds.withWidth((float) (width * clamped)), radiusMd);
    }
}

void MixotypeLookAndFeel::drawCallOutBoxBackground(juce::CallOutBox& box, juce::Graphics& g,
                                                   const juce::Path& path, juce::Image& cachedImage)
{
    // CallOutBox popups (UiDesign.md §2.1 --bg-elevated): the default V4
    // colour scheme's light widgetBackground would paint a light box around
    // the dark content. Drop shadow + elevated surface + 1px default border
    // (same popup treatment as the tooltips, §8.5).
    if (cachedImage.isNull())
    {
        cachedImage = { juce::Image::ARGB, box.getWidth(), box.getHeight(), true,
                        *g.getInternalContext().getPreferredImageTypeForTemporaryImages() };
        cachedImage.setBackupEnabled(false);
        juce::Graphics g2(cachedImage);
        juce::DropShadow(juce::Colours::black.withAlpha(0.7f), 8, { 0, 2 }).drawForPath(g2, path);
    }

    g.setColour(juce::Colours::black);
    g.drawImageAt(cachedImage, 0, 0);

    g.setColour(elevatedColour);
    g.fillPath(path);
    g.setColour(borderColour);
    g.strokePath(path, juce::PathStrokeType(1.0f));
}

bool MixotypeLookAndFeel::areScrollbarButtonsVisible()
{
    // §5.6: no up/down or left/right arrow buttons
    return false;
}

int MixotypeLookAndFeel::getMinimumScrollbarThumbSize(juce::ScrollBar&)
{
    // JUCE hides a scrollbar when its length is below 32 + this value; the mixer sends
    // section is only ~2 rows tall, so a small value keeps it drawn
    return 4;
}

void MixotypeLookAndFeel::drawScrollbar(juce::Graphics& g, juce::ScrollBar& scrollbar,
                                        int x, int y, int width, int height,
                                        bool isScrollbarVertical, int thumbStartPosition, int thumbSize,
                                        bool isMouseOver, bool isMouseDown)
{
    // §5.6: trough in surface colour at 25% alpha; thumb 12% by default, 50% on hover,
    // 50% + brightened when pressed
    g.setColour(faderTrackColour.withAlpha(0.25f));
    g.fillRoundedRectangle((float) x + 1.0f, (float) y + 1.0f,
                           (float) width - 2.0f, (float) height - 2.0f, cornerRadius);

    if (thumbSize <= 0)
        return;

    // Also show prominently while the mouse is over the scrollbar's owner component (the
    // scrollbar itself can only sense its own hover)
    bool prominent = isMouseOver || isMouseDown;
    if (! prominent)
        if (auto* owner = scrollbar.getParentComponent())
            prominent = owner->getScreenBounds().contains(juce::Desktop::getMousePosition());

    auto thumbColour = scrollbar.findColour(juce::ScrollBar::thumbColourId);
    if (isMouseDown)
        thumbColour = thumbColour.withAlpha(0.5f).brighter(0.25f);
    else if (prominent)
        thumbColour = thumbColour.withAlpha(0.5f);
    else
        thumbColour = thumbColour.withAlpha(0.12f);

    g.setColour(thumbColour);
    if (isScrollbarVertical)
        g.fillRoundedRectangle((float) x + 2.0f, (float) thumbStartPosition,
                               (float) width - 4.0f, (float) thumbSize, cornerRadius);
    else
        g.fillRoundedRectangle((float) thumbStartPosition, (float) y + 2.0f,
                               (float) thumbSize, (float) height - 4.0f, cornerRadius);
}

//==============================================================================
// menu bar (prototype .menu-bar)

void MixotypeLookAndFeel::drawMenuBarBackground(juce::Graphics& g, int width, int height,
                                                bool, juce::MenuBarComponent&)
{
    // Panel background + 1px bottom divider (prototype .menu-bar: --bg-panel +
    // border-bottom --divider)
    g.fillAll(panelColour);
    g.setColour(dividerColour);
    g.fillRect(0, height - 1, width, 1);
}

void MixotypeLookAndFeel::drawMenuBarItem(juce::Graphics& g, int width, int height, int,
                                          const juce::String& itemText, bool isMouseOverItem,
                                          bool isMenuOpen, bool, juce::MenuBarComponent& menuBar)
{
    // Secondary colour at rest; hover background + primary on hover/open (prototype
    // .menu-item:hover)
    if (isMenuOpen || isMouseOverItem)
    {
        g.fillAll(hoverColour);
        g.setColour(textColour);
    }
    else
    {
        g.setColour(textSecondary);
    }

    g.setFont(getMenuBarFont(menuBar, 0, itemText));
    g.drawText(itemText, juce::Rectangle<int>(space3, 0, width - space6, height),
               juce::Justification::centredLeft);
}

int MixotypeLookAndFeel::getDefaultMenuBarHeight()
{
    return menuBarHeight; // spec §6.2: fixed 28px
}

int MixotypeLookAndFeel::getMenuBarItemWidth(juce::MenuBarComponent& menuBar, int itemIndex,
                                             const juce::String& itemText)
{
    // Text width + 12px horizontal padding on each side (the horizontal part of the
    // prototype .menu-item padding 3px 10px)
    return juce::GlyphArrangement::getStringWidthInt(getMenuBarFont(menuBar, itemIndex, itemText),
                                                     itemText) + space6;
}

juce::Font MixotypeLookAndFeel::getMenuBarFont(juce::MenuBarComponent&, int, const juce::String&)
{
    return monoFont(fontBase); // monospace 13px (prototype .menu-item font-size 13px)
}

//==============================================================================
// toolbar (juce::Toolbar system, spec §6.8)

void MixotypeLookAndFeel::paintToolbarBackground(juce::Graphics& g, int width, int height,
                                                 juce::Toolbar&)
{
    // Panel background + 1px bottom divider (same structure as the menu bar; prototype
    // .tool-bar: --bg-panel + bottom divider)
    g.fillAll(panelColour);
    g.setColour(dividerColour);
    g.fillRect(0, height - 1, width, 1);
}

void MixotypeLookAndFeel::paintToolbarButtonBackground(juce::Graphics&, int, int,
                                                       bool, bool, juce::ToolbarItemComponent&)
{
    // Module backgrounds are not drawn here: a module as a whole is not a button
    // (isBeingUsedAsAButton = false, so this is never called anyway); the controls inside a
    // module (ComboBox/ToggleButton) draw their own state backgrounds.
}

//==============================================================================
// fonts (spec §3: monospace system)

juce::Font MixotypeLookAndFeel::getTextButtonFont(juce::TextButton& button, int)
{
    // Button font sizes: transport labels 14px (§3.3), the "+" add-automation
    // button is a 15px glyph; everything else 15px. (The browser mode tabs are
    // no longer TextButtons — their 14px text is drawn by ModeTabBar, §5.12.)
    const auto text = button.getButtonText();
    float size = fontBase;
    if (text == "Play" || text == "Pause" || text == "Stop" || text == "Loop")
        size = fontSm;
    return monoFont(size);
}

juce::Font MixotypeLookAndFeel::getPopupMenuFont()
{
    return monoFont(fontBase);
}

void MixotypeLookAndFeel::drawButtonText(juce::Graphics& g, juce::TextButton& button,
                                         bool, bool)
{
    // No horizontal compression and no font shrinking (UiDesign.md §8.8): the
    // stock LookAndFeel_V2 implementation lets drawFittedText squeeze the
    // text down to 70% to fit narrow buttons ("Create Project" in an 84px
    // button ends up visually shrunk). Drawing with a minimum scale of 1.0
    // renders over-wide texts at their natural width, truncated with an
    // ellipsis — the fix is a shorter button text, not a smaller font.
    const auto font = getTextButtonFont(button, button.getHeight());
    g.setFont(font);
    g.setColour(button.findColour(button.getToggleState() ? juce::TextButton::textColourOnId
                                                          : juce::TextButton::textColourOffId)
                    .withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.5f));
    g.drawFittedText(button.getButtonText(), button.getLocalBounds(),
                     juce::Justification::centred,
                     jmax(1, (int) (button.getHeight() / font.getHeight())),
                     1.0f);
}

//==============================================================================
// custom window title bar (ChromeWindow, §5.13)

MixotypeLookAndFeel::ChromeCloseButton::ChromeCloseButton()
    : juce::Button("close")
{
}

void MixotypeLookAndFeel::ChromeCloseButton::paintButton(juce::Graphics& g,
                                                         bool isMouseOverButton,
                                                         bool isButtonDown)
{
    // Square background: transparent at rest, red on hover/press (functional colour
    // state-error — closing is a destructive action; slightly darker when pressed)
    if (isButtonDown)
        g.setColour(stateError.darker(0.15f));
    else if (isMouseOverButton)
        g.setColour(stateError);
    else
        g.setColour(juce::Colours::transparentBlack);
    g.fillRect(getLocalBounds());

    // X icon: 45° diagonals of a square centred in the button (1.5px stroke).
    // Note that reduced() cannot be used for a uniform inset — the button is not square
    // (width = height × 1.2), so a same-pixel inset would squash the icon; instead the
    // square is sized proportionally from the shorter side.
    const auto side = jmin(getWidth(), getHeight()) * 0.40f;
    const auto half = side * 0.5f;
    const auto cx = getWidth() * 0.5f, cy = getHeight() * 0.5f;
    g.setColour((isMouseOverButton || isButtonDown) ? textOnAccent() : textSecondary);
    g.drawLine(cx - half, cy - half, cx + half, cy + half, 1.5f);
    g.drawLine(cx - half, cy + half, cx + half, cy - half, 1.5f);
}



juce::Button* MixotypeLookAndFeel::createDocumentWindowButton(int buttonType)
{
    if (buttonType == juce::DocumentWindow::closeButton)
        return new ChromeCloseButton();
    if (buttonType == juce::DocumentWindow::maximiseButton)
        return new ChromeMaxButton();
    // No window currently uses the minimise button; let V4's default style handle it
    return LookAndFeel_V4::createDocumentWindowButton(buttonType);
}

void MixotypeLookAndFeel::ChromeMaxButton::paintButton(juce::Graphics& g,
                                                       bool isMouseOverButton,
                                                       bool isButtonDown)
{
    // Square background: transparent at rest, hover/active tints (non-destructive —
    // maximising a window is not a destructive action, so no red)
    if (isButtonDown)
        g.setColour(activeColour);
    else if (isMouseOverButton)
        g.setColour(hoverColour);
    else
        g.setColour(juce::Colours::transparentBlack);
    g.fillRect(getLocalBounds());

    // Icon: secondary at rest, primary on hover/press (1.5px strokes, same
    // weight as the close button's X)
    g.setColour((isMouseOverButton || isButtonDown) ? textColour : textSecondary);

    const auto side = jmin(getWidth(), getHeight()) * 0.44f;
    const auto cx = getWidth() * 0.5f, cy = getHeight() * 0.5f;

    if (! getToggleState())
    {
        // Maximise: a square outline
        g.drawRect(juce::Rectangle<float>(cx - side * 0.5f, cy - side * 0.5f,
                                          side, side),
                   1.5f);
    }
    else
    {
        // Restore: a back square peeking out to the right/below of a front
        // square (drawn first so the front covers its left/top edges)
        const auto sq = side * 0.62f;
        const auto d = side * 0.22f;
        g.drawRect(juce::Rectangle<float>(cx - sq * 0.5f + d, cy - sq * 0.5f + d,
                                          sq, sq),
                   1.5f);
        g.drawRect(juce::Rectangle<float>(cx - sq * 0.5f, cy - sq * 0.5f,
                                          sq, sq),
                   1.5f);
    }
}

MixotypeLookAndFeel::ChromeMaxButton::ChromeMaxButton()
    : juce::Button("maximise")
{
}

void MixotypeLookAndFeel::drawDocumentWindowTitleBar(juce::DocumentWindow& window,
                                                     juce::Graphics& g,
                                                     int w, int h,
                                                     int titleSpaceX, int titleSpaceW,
                                                     const juce::Image* icon, bool)
{
    if (w * h == 0)
        return;

    // Title bar base: panel colour + 1px bottom divider (same structure as the menu bar, §5.10)
    g.setColour(panelColour);
    g.fillAll();
    g.setColour(dividerColour);
    g.drawHorizontalLine(h - 1, 0.0f, (float) w);

    // Product icon at the far left (set via DocumentWindow::setIcon, e.g.
    // ChromeWindow::setIcon(MixotypeLookAndFeel::getAppIcon())): a square, drawn at
    // title-bar height minus 2×4px margins (18px on the 26px bar), vertically centred;
    // then the "Mixotype" brand text (bold accent).
    int brandX = titleSpaceX;
    if (icon != nullptr && icon->isValid())
    {
        const int iconSize = h - 2 * space1;
        // Pre-scaled, per-size cached variant: drawn 1:1 (no renderer downscaling,
        // which would jag the 1024px PNG badly at 18px).
        const auto& drawnIcon = MixotypeLookAndFeel::getAppIcon(iconSize);
        g.drawImageWithin(drawnIcon, titleSpaceX, (h - iconSize) / 2, iconSize, iconSize,
                          juce::RectanglePlacement::stretchToFit, false);
        brandX += iconSize + space2;
    }

    // "Mixotype" brand text: bold in the accent colour
    const juce::String brand = "Mixotype";
    const auto brandFont = monoFont(fontSm, juce::Font::bold);
    g.setFont(brandFont);
    g.setColour(accentColour);
    g.drawText(brand, brandX, 0, titleSpaceW, h,
               juce::Justification::centredLeft, false);

    // Window name after the brand text (secondary colour, e.g. a plugin name /
    // "Audio Settings"), truncated when too wide
    const auto& name = window.getName();
    if (name.isNotEmpty())
    {
        const auto nameX = brandX
                           + juce::GlyphArrangement::getStringWidthInt(brandFont, brand) + space2;
        g.setFont(monoFont(fontSm));
        g.setColour(textSecondary);
        g.drawText(name, nameX, 0, jmax(0, titleSpaceX + titleSpaceW - nameX), h,
                   juce::Justification::centredLeft, false);
    }
}
