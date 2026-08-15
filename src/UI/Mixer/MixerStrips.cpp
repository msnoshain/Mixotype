// The mixer's channel strips: TrackStrip (one per audio/midi/group track)
// and MasterStrip (the master bus, unified with the track strips: INSERT and
// POST-FADER plugin sections, M/S, pan, fused fader-meter). Covers strip
// construction, layout, the 30 Hz engine-state sync, routing combo management
// and the FX "+" buttons. The slot-level child components (insert/send slots,
// add buttons, splitter bars) live in MixerStripComponents.cpp; the panel
// itself in MixerPanel.cpp.
#include "MixerPanel.h"
#include "../MixotypeLookAndFeel.h"
#include "../UiHelpers.h"
#include "../../Utils/GainConversions.h"

namespace
{
    // ---- Fader/meter dB scale (UiDesign.md §8.2) ----

    // One mark on the fader's or the meter's scale: its position in the
    // travel (0 bottom .. 1 top) plus an optional number label (nullptr
    // draws a bare tick).
    struct ScaleMark
    {
        float position;
        const char* label;
    };

    // Scale tick position (0 bottom .. 1 top) for a dBFS value: the inverse
    // of peakToMeterLevel's segments (same breakpoints -6/-12/-30/-60 dBFS
    // at 0.90/0.80/0.25/0.0), so a tick sits exactly where the bar's fill
    // tops out for that dBFS value.
    constexpr float meterScalePosition(float dBfs)
    {
        constexpr float neg6Pos  = 0.90f;
        constexpr float neg12Pos = 0.80f;
        constexpr float neg30Pos = 0.25f;
        if (dBfs >= -6.0f)
            return neg6Pos + (dBfs + 6.0f) / 6.0f * (1.0f - neg6Pos);
        if (dBfs >= -12.0f)
            return neg12Pos + (dBfs + 12.0f) / 6.0f * (neg6Pos - neg12Pos);
        if (dBfs >= -30.0f)
            return neg30Pos + (dBfs + 30.0f) / 18.0f * (neg12Pos - neg30Pos);
        return neg30Pos + (dBfs + 30.0f) / 30.0f * neg30Pos;
    }

    // Draws the marks top-down, hiding any that sits closer than minGapPx
    // (of actual travel) to the previously DRAWN mark — a 13px label is
    // ~17px tall, so adjacent labels would overlap at smaller gaps. A short
    // travel therefore keeps only the spread-out values (+6/0/-12/-24); a
    // tall one shows all six. drawMark receives the pixel y relative to the
    // travel's top.
    template <typename MarkFn>
    void drawAdaptiveMarks(juce::Graphics& g, float travelHeight, float minGapPx,
                           const ScaleMark* marks, int count, MarkFn&& drawMark)
    {
        float lastY = -minGapPx; // guarantees the first mark (y grows downward)
        for (int i = 0; i < count; ++i)
        {
            const float y = travelHeight * (1.0f - marks[i].position);
            if (y - lastY < minGapPx)
                continue; // too close to the previous kept mark: drop it
            lastY = y;
            drawMark(g, y, marks[i]);
        }
    }

    // The fader's scale marks: +6/0/-3/-6/-12/-24 dB on the fader's own
    // taper (gainToNormalized, GainConversions) — +6 dB at the top, 0 dB at
    // 85% of the travel, -3 at 72%, -6 at 60%, -12 at 40%, -24 at 20%
    // (UiDesign.md §8.2).
    const ScaleMark* faderScaleMarks(int& count)
    {
        static const ScaleMark marks[] =
        {
            { gainToNormalized(std::pow(10.0f, 6.0f / 20.0f)),    "+6"  },
            { gainToNormalized(std::pow(10.0f, 0.0f / 20.0f)),    "0"   },
            { gainToNormalized(std::pow(10.0f, -3.0f / 20.0f)),   "-3"  },
            { gainToNormalized(std::pow(10.0f, -6.0f / 20.0f)),   "-6"  },
            { gainToNormalized(std::pow(10.0f, -12.0f / 20.0f)),  "-12" },
            { gainToNormalized(std::pow(10.0f, -24.0f / 20.0f)),  "-24" },
        };
        count = (int) juce::numElementsInArray(marks);
        return marks;
    }

    // The meter's scale ticks: 0/-3/-6/-12/-24 dBFS with their dBFS labels
    // drawn right of each tick (UiDesign.md §8.2); positions from the
    // meter's own mapping.
    constexpr ScaleMark meterScaleMarks[] =
    {
        { meterScalePosition(0.0f),   "0"   },
        { meterScalePosition(-3.0f),  "-3"  },
        { meterScalePosition(-6.0f),  "-6"  },
        { meterScalePosition(-12.0f), "-12" },
        { meterScalePosition(-24.0f), "-24" },
    };

    // Right edge of the meter labels' right-aligned column: the meter
    // column's right edge + 2px margin + the widest label. Right-aligning
    // INTO the bar would let the labels overlap the meter, and a fixed
    // column width keeps every label's right edge on the same line
    // (UiDesign.md §8.2).
    float meterLabelColumnRight(juce::Rectangle<int> meterArea)
    {
        const auto font = MixotypeLookAndFeel::monoFont(12.0f);
        float maxLabelW = 0.0f;
        for (const auto& mark : meterScaleMarks)
            if (mark.label != nullptr)
                maxLabelW = juce::jmax(maxLabelW,
                                       juce::GlyphArrangement::getStringWidth(font, mark.label));
        return (float) meterArea.getRight() + 2.0f + maxLabelW;
    }

    // The fader's dB scale, drawn in the fader column left of the track
    // line: numbers right-aligned 2px clear of the thumb's sweep, with a
    // short tick pointing at the track line. Drawn UNDER the thumb in
    // drawLinearSlider so a passing thumb covers the tick like a real
    // console cap while the number stays visible beside it.
    void drawFaderScale(juce::Graphics& g, juce::Rectangle<int> travel, float trackX)
    {
        // The scale sits RIGHT of the track line: numbers start 2px past
        // the thumb's sweep (never occluded), a short tick spans from the
        // line towards the number, drawn under the thumb so a passing thumb
        // covers it like a real console cap.
        const float thumbRight = trackX + MixotypeLookAndFeel::faderThumbWidth * 0.5f;
        // Numbers are right-aligned into a column flush against the strip's
        // right edge (2px margin), clear of the thumb's sweep; the tick
        // keeps a fixed length pointing from the line towards the numbers.
        const float labelLeft  = thumbRight + 2.0f;
        const float labelRight = (float) travel.getRight() - 2.0f;
        const float tickLeft   = trackX + 2.0f;
        const float tickRight  = thumbRight + 2.0f;

        // 12px mono (one step below the 13px auxiliary text; same size as
        // the "Height" strip label, UiDesign.md §8.1) and the tertiary
        // colour, dimmer than the readouts — the scale reads as quiet
        // background furniture next to the fader.
        g.setFont(MixotypeLookAndFeel::monoFont(12.0f));
        // Resolve the marks array and its count as separate statements:
        // argument evaluation order is unspecified in C++, so passing
        // faderScaleMarks(markCount) and markCount in the same call could
        // hand over the pre-call value (0) as the count.
        int markCount = 0;
        const ScaleMark* marks = faderScaleMarks(markCount);
        drawAdaptiveMarks(g, (float) travel.getHeight(), MixotypeLookAndFeel::faderScaleMinGap,
                          marks, markCount,
                          [travel, tickLeft, tickRight, labelLeft, labelRight](juce::Graphics& gg,
                                                                               float y, const ScaleMark& mark)
                          {
                              const float cy = (float) travel.getY() + y - 0.5f;
                              gg.setColour(MixotypeLookAndFeel::textTertiary);
                              gg.fillRect(tickLeft, cy, tickRight - tickLeft, 1.0f);
                              if (mark.label != nullptr)
                              {
                                  gg.setColour(MixotypeLookAndFeel::textTertiary);
                                  gg.drawText(mark.label,
                                              juce::Rectangle<float>(labelLeft, cy - 8.0f,
                                                                     labelRight - labelLeft, 16.0f),
                                              juce::Justification::centredRight);
                              }
                          });
    }

    // Shared peak-meter drawing for the track strips and the master strip.
    // meterRect is the full desired bar area (the strips pass the meter
    // column left of the fader - UiDesign.md §6.6). The meter is a vertical
    // LED strip: equal-height segments with gaps between them, not a
    // continuous bar. The fill grows on a dB scale (peakToMeterLevel,
    // GainConversions):
    // 0 dBFS at the top, -60 dBFS at the bottom, the most-used range
    // 0..-30 dBFS spans the top 75%, and the top 20% covers 0..-12 dBFS so
    // windowed-RMS loud material still reaches into it (reference points
    // -6/-12/-30 dBFS at 0.90/0.80/0.25). Each LED's colour follows the
    // continuous gradient blue (bottom, -60 dBFS) → red (top, 0 dBFS)
    // (UiDesign.md §8.2): a low level glows blue, a hot level red. `hInset`
    // is the horizontal breathing room per bar:
    // 1 (default) for the single bar's margins, 0 for the split stereo
    // halves - reduced() would otherwise inset each half on BOTH sides and
    // leave a 2px gap between the two channels' bars.
    void drawPeakMeter(juce::Graphics& g, float level, juce::Rectangle<int> meterRect,
                       int hInset = 1, float labelRightX = -1.0f)
    {
        meterRect = meterRect.reduced(hInset, 4);

        g.setColour(MixotypeLookAndFeel::surfaceColour);
        g.fillRoundedRectangle(meterRect.toFloat(), 1.0f);

        const float normalizedLevel = peakToMeterLevel(juce::jlimit(0.0f, 1.0f, level));
        const float fillTop = (float) meterRect.getBottom()
                              - meterRect.getHeight() * normalizedLevel;

        // LED strip stacked from the bottom; the count adapts to the bar
        // height so the strip always fills the column. An LED lights once
        // the fill reaches its midpoint. Its colour is its position in the
        // strip (gradient bottom → top), independent of the level; the
        // position is raised to mixerMeterGradientPower so blue dominates
        // the low/mid range and the strip only turns red near the top
        // (UiDesign.md §8.2).
        const float ledH = (float) MixotypeLookAndFeel::mixerMeterLedHeight;
        const float ledGap = (float) MixotypeLookAndFeel::mixerMeterLedGap;
        const float pitch = ledH + ledGap;
        const int count = juce::jmax(1, (int) ((meterRect.getHeight() + ledGap) / pitch));
        const float bottom = (float) meterRect.getBottom();
        const float x = (float) meterRect.getX();
        const float w = (float) meterRect.getWidth();

        for (int i = 0; i < count; ++i)
        {
            const float ledTop = bottom - i * pitch - ledH;
            const juce::Rectangle<float> led(x, ledTop, w, ledH);
            if (fillTop <= ledTop + ledH * 0.5f)
            {
                const float p = (float) i / (float) (count - 1);
                const float t = std::pow(p, MixotypeLookAndFeel::mixerMeterGradientPower);
                g.setColour(MixotypeLookAndFeel::meterLowColour.interpolatedWith(
                    MixotypeLookAndFeel::meterHighColour, t));
            }
            else
            {
                g.setColour(MixotypeLookAndFeel::meterLedOffColour);
            }
            g.fillRoundedRectangle(led, 1.0f);
        }

        // Scale ticks at the meter's own dBFS positions (0/-3/-6/-12/-24,
        // UiDesign.md §8.2): 1px lines across the bar with their dBFS label
        // right of each tick, hidden top-down while the labels would overlap
        // (meterScaleMinGap). For a split stereo bar the halves are drawn
        // back to back, so the two half-width ticks line up as one
        // continuous line across the column; both halves draw the same label
        // right-aligned into the shared label column (labelRightX, see
        // meterLabelColumnRight), so it appears once.
        g.setColour(MixotypeLookAndFeel::textTertiary);
        g.setFont(MixotypeLookAndFeel::monoFont(12.0f));
        drawAdaptiveMarks(g, (float) meterRect.getHeight(), MixotypeLookAndFeel::meterScaleMinGap,
                          meterScaleMarks, (int) juce::numElementsInArray(meterScaleMarks),
                          [meterRect, labelRightX](juce::Graphics& gg, float y, const ScaleMark& mark)
                          {
                              const float cy = (float) meterRect.getY() + y - 0.5f;
                              gg.fillRect((float) meterRect.getX(), cy,
                                          (float) meterRect.getWidth(), 1.0f);
                              if (labelRightX >= 0.0f && mark.label != nullptr)
                              {
                                  // Label right of the tick, vertically
                                  // centred on it, right-aligned into a
                                  // column flush against the strip's right
                                  // edge (2px margin) — the same quiet
                                  // furniture style as the fader's scale
                                  // numbers (12px mono, tertiary).
                                  gg.setColour(MixotypeLookAndFeel::textTertiary);
                                  const float labelW = juce::GlyphArrangement::getStringWidth(
                                      gg.getCurrentFont(), mark.label);
                                  gg.drawText(mark.label,
                                              juce::Rectangle<float>(labelRightX - labelW,
                                                                     cy - 8.0f, labelW, 16.0f),
                                              juce::Justification::centredRight);
                              }
                          });
    }

    // Peak hold with exponential decay; shared by both strip types.
    float decayPeak(float current, float newPeak)
    {
        constexpr float decayFactor = 0.82f;
        return juce::jmax(juce::jmin(1.0f, newPeak), current * decayFactor);
    }

    // Uniform slot layout for every plugin list (UiDesign.md §5.10):
    // slotHeight-tall slots on the rowPitch, each filling the list's width.
    template <typename SlotT>
    void layoutSlotList(const juce::OwnedArray<SlotT>& slots, int listW,
                        int rowPitch, int slotHeight)
    {
        for (int i = 0; i < slots.size(); ++i)
            slots[i]->setBounds(0, i * rowPitch, listW, slotHeight);
    }

    // Re-syncs one slot LED/button from the engine state (the button is a
    // projection of the engine, not an independent copy: bypass/mute can
    // change through menus, RPC or automation).
    void resyncToggle(juce::Button& btn, bool engineValue)
    {
        if (btn.getToggleState() != engineValue)
            btn.setToggleState(engineValue, juce::dontSendNotification);
    }

    class PanSliderLookAndFeel : public MixotypeLookAndFeel
    {
    public:
        void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                              float sliderPos, float minSliderPos, float maxSliderPos,
                              const juce::Slider::SliderStyle style,
                              juce::Slider& slider) override
        {
            if (style != juce::Slider::LinearHorizontal)
            {
                MixotypeLookAndFeel::drawLinearSlider(g, x, y, width, height, sliderPos,
                                                      minSliderPos, maxSliderPos, style, slider);
                return;
            }

            juce::Rectangle<float> track((float) x, (float) y + (height - sliderTrackWidth) * 0.5f,
                                         (float) width, sliderTrackWidth);
            g.setColour(faderTrackColour);
            g.fillRoundedRectangle(track, 2.0f);

            // Centre tick (prototype .pan-slider-center): a 1px × 8px vertical
            // line at the 50% position.
            const float centreX = (float) x + width * 0.5f;
            g.setColour(textTertiary);
            g.fillRect(centreX - 0.5f, (float) y + (height - 8.0f) * 0.5f, 1.0f, 8.0f);

            // accent fill extends from the centre towards the current value
            juce::Rectangle<float> accent = track;
            if (sliderPos >= centreX)
                accent = accent.withLeft(centreX).withRight(sliderPos);
            else
                accent = accent.withRight(centreX).withLeft(sliderPos);

            g.setColour(accentColour.withAlpha(0.9f));
            g.fillRoundedRectangle(accent, 2.0f);

            juce::Rectangle<float> thumb(sliderPos - sliderThumbSize * 0.5f,
                                         (float) y + (height - sliderThumbSize) * 0.5f,
                                         sliderThumbSize, sliderThumbSize);
            g.setColour(textColour);
            g.fillRoundedRectangle(thumb, cornerRadius);
        }
    };

    // The mixer volume fader (UiDesign.md §8.2): the
    // level meter sits in a column LEFT of the fader, so this LAF draws no
    // background at all - just a thin dim white track line and a solid
    // tall/narrow thumb with real-fader proportions. No accent fill: the
    // thumb position itself carries the value.
    class FaderMeterLookAndFeel : public MixotypeLookAndFeel
    {
    public:
        void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                              float sliderPos, float minSliderPos, float maxSliderPos,
                              const juce::Slider::SliderStyle style,
                              juce::Slider& slider) override
        {
            if (style != juce::Slider::LinearVertical)
            {
                MixotypeLookAndFeel::drawLinearSlider(g, x, y, width, height, sliderPos,
                                                      minSliderPos, maxSliderPos, style, slider);
                return;
            }

            // Track: a thin dim white line, centred in the fader column.
            juce::Rectangle<float> track((float) x + (width - faderLineWidth) * 0.5f,
                                         (float) y, faderLineWidth, (float) height);
            g.setColour(faderLineColour);
            g.fillRoundedRectangle(track, 1.0f);

            // dB scale (UiDesign.md §8.2): numbers at +6/0/-3/-6/-12/-24 dB
            // on the fader's taper, drawn UNDER the thumb — a passing thumb
            // covers the tick like a real console cap while the number stays
            // visible left of it. Marks closer than faderScaleMinGap are
            // hidden, so a short fader travel shows only the spread-out
            // values (+6/0/-12/-24).
            drawFaderScale(g, juce::Rectangle<int>(x, y, width, height), track.getX());

            // Thumb: tall/narrow, real-fader proportions (§6.6).
            juce::Rectangle<float> thumb((float) x + (width - faderThumbWidth) * 0.5f,
                                         sliderPos - faderThumbHeight * 0.5f,
                                         faderThumbWidth, faderThumbHeight);
            g.setColour(faderThumbColour);
            g.fillRoundedRectangle(thumb, cornerRadius);
        }
    };

    // Shared M/S button wiring for both strip types (track strips / master):
    // square toggle buttons bound to the track's mute/solo, one undo action
    // per click. `getTrack` resolves the strip's track on every click, so the
    // engine stays the single source of truth.
    void setupMuteSoloButtons(juce::Component& owner, ProjectManager& projectManager,
                              juce::ToggleButton& muteBtn, juce::ToggleButton& soloBtn,
                              const std::function<Track*()>& getTrack)
    {
        muteBtn.setClickingTogglesState(true);
        muteBtn.setButtonText("M");
        muteBtn.setColour(juce::ToggleButton::textColourId, juce::Colours::white);
        muteBtn.onClick = [&projectManager, &muteBtn, getTrack]
        {
            ProjectManager::UndoScope scope(projectManager);
            if (auto* track = getTrack())
                track->setMute(muteBtn.getToggleState());
        };
        owner.addAndMakeVisible(muteBtn);

        soloBtn.setClickingTogglesState(true);
        soloBtn.setButtonText("S");
        soloBtn.setColour(juce::ToggleButton::textColourId, juce::Colours::white);
        soloBtn.onClick = [&projectManager, &soloBtn, getTrack]
        {
            ProjectManager::UndoScope scope(projectManager);
            if (auto* track = getTrack())
                track->setSolo(soloBtn.getToggleState());
        };
        owner.addAndMakeVisible(soloBtn);

        // FX tracks are never manually soloed (their input comes from other
        // tracks' sends; soloing one would mute its sources and silence it):
        // the button stays clickable-off, but it still shows the engine's
        // effective solo - it lights while a soloed source keeps this FX
        // track audible (the 30 Hz projection reads isEffectivelySoloed).
        if (auto* track = getTrack())
            soloBtn.setEnabled(track->canBeSoloed());
    }

    // Shared scrollable-list setup for the strips' viewports (inserts/sends
    // on track strips, pre/post-fader on the master): thin scrollbar, no
    // auto-hide, container attached.
    void setupListViewport(juce::Viewport& viewport, juce::Component& container,
                           juce::Component& owner, int scrollBarThickness)
    {
        viewport.setScrollBarsShown(true, false);
        viewport.setScrollBarThickness(scrollBarThickness);
        viewport.setViewedComponent(&container, false);
        viewport.getVerticalScrollBar().setAutoHide(false);
        owner.addAndMakeVisible(viewport);
    }

    // Resolve a send / output target id to its display name: the master bus
    // is shown as "Master", group tracks by their current name, a stale id
    // (track already removed) as "?". Called every 30 Hz tick, so the name is
    // always re-resolved live - a rename must show up without any rebuild.
    juce::String targetDisplayName(Engine& engine, int target)
    {
        // "Master" is translated here (it feeds the send labels and the send
        // control popup titles, which re-resolve every tick).
        if (target == -1)
            return juce::translate("Master");
        if (auto* t = engine.getTrack(target))
            return t->getName();
        return "?";
    }

}

// Shared fader + pan setup for both strip types (track strips / master):
// dB-tapered volume fader (normalizedToGain, GainConversions) and a centred
// pan slider, both wired to the engine through `getTrack` with one undo
// gesture per drag; plus the two value readouts (below the pan / fader) with
// their double-click edit handlers.
void MixerPanel::setupFaderAndPan(juce::Component& owner, ProjectManager& projectManager,
                                  juce::Slider& volumeFader, juce::Slider& panSlider,
                                  ValueReadout& panValueLabel, ValueReadout& faderValueLabel,
                                  std::unique_ptr<juce::LookAndFeel>& faderLookAndFeel,
                                  std::unique_ptr<juce::LookAndFeel>& panLookAndFeel,
                                  std::unique_ptr<ProjectManager::UndoScope>& undoScope,
                                  const std::function<Track*()>& getTrack)
{
    panLookAndFeel = std::make_unique<PanSliderLookAndFeel>();
    panSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    panSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    panSlider.setRange(-1.0, 1.0, 0.01);
    panSlider.setDoubleClickReturnValue(true, 0.0);
    panSlider.setLookAndFeel(panLookAndFeel.get());
    ProjectManager::attachUndoGesture(panSlider, projectManager, undoScope);
    panSlider.onValueChange = [&panSlider, getTrack]
    {
        if (auto* track = getTrack())
            track->setPan((float) panSlider.getValue());
    };
    owner.addAndMakeVisible(panSlider);

    faderLookAndFeel = std::make_unique<FaderMeterLookAndFeel>();
    volumeFader.setSliderStyle(juce::Slider::LinearVertical);
    volumeFader.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    // dB taper (GainConversions): the slider holds a normalized dB
    // position 0..1 (bottom=-inf, top=+6 dB, 0 dB at ~1/3 from top); the
    // linear gain is recovered by normalizedToGain. Both strip types use
    // the same range, in lockstep with Track::setVolume's [0..2] clamp.
    volumeFader.setRange(0.0, 1.0, 0.0);
    // The fader draws on top of the meter (see paint/drawMeter): the LAF
    // leaves the background transparent so the meter shows through.
    volumeFader.setLookAndFeel(faderLookAndFeel.get());
    ProjectManager::attachUndoGesture(volumeFader, projectManager, undoScope);
    volumeFader.onValueChange = [&volumeFader, getTrack]
    {
        if (auto* track = getTrack())
            track->setVolume(normalizedToGain((float) volumeFader.getValue()));
    };
    owner.addAndMakeVisible(volumeFader);

    // Value readouts below the pan / fader (UiDesign.md §8.2). The label
    // text is refreshed by the 30 Hz sync loop (updateFromTrack /
    // refreshFromEngine); double-click opens an overlay editor that parses
    // the typed text back into the engine (one undo action per edit, like
    // one slider drag).
    panValueLabel.setEditHandlers(
        [getTrack]
        {
            auto* t = getTrack();
            return t != nullptr ? UiHelpers::formatPanValue(t->getPan()) : juce::String("C");
        },
        [&projectManager, getTrack](const juce::String& text)
        {
            float pan;
            if (!UiHelpers::parsePanInput(text, pan))
                return false;
            ProjectManager::UndoScope scope(projectManager);
            if (auto* t = getTrack())
                t->setPan(pan);
            return true;
        });
    owner.addAndMakeVisible(panValueLabel);

    faderValueLabel.setEditHandlers(
        [getTrack]
        {
            auto* t = getTrack();
            return t != nullptr ? UiHelpers::formatFaderValue(t->getVolume()) : juce::String("-inf");
        },
        [&projectManager, getTrack](const juce::String& text)
        {
            float gain;
            if (!UiHelpers::parseFaderInput(text, gain))
                return false;
            ProjectManager::UndoScope scope(projectManager);
            if (auto* t = getTrack())
                t->setVolume(gain);
            return true;
        });
    owner.addAndMakeVisible(faderValueLabel);
}

MixerPanel::ValueReadout::ValueReadout()
{
    // Monospace auxiliary value text (UiDesign.md §8.2): 13px, secondary
    // colour, no label border so the text centres cleanly in its row.
    setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontXs));
    setMinimumHorizontalScale(1.0f);
    setBorderSize({});
    setJustificationType(juce::Justification::centred);
    setColour(juce::Label::textColourId, MixotypeLookAndFeel::textSecondary);
}

void MixerPanel::ValueReadout::setEditHandlers(std::function<juce::String()> initialText,
                                               std::function<bool(const juce::String&)> commit)
{
    getInitialText = std::move(initialText);
    onCommit = std::move(commit);
}

void MixerPanel::ValueReadout::updateText(const juce::String& newText)
{
    setText(newText, juce::dontSendNotification);
}

void MixerPanel::ValueReadout::mouseDoubleClick(const juce::MouseEvent& e)
{
    juce::Label::mouseDoubleClick(e);
    startEditing();
}

void MixerPanel::ValueReadout::startEditing()
{
    if (getInitialText == nullptr || onCommit == nullptr)
        return;

    // Same overlay-editor pattern as the name rename: Enter / focus loss
    // commits. On commit the label re-projects the engine value - a rejected
    // parse (garbage text) shows the unchanged value immediately instead of
    // waiting for the next 30 Hz sync tick.
    overlay.show(*this, getLocalBounds(), getInitialText(), getFont(),
                 [this](const juce::String& text)
                 {
                     onCommit(text);
                     updateText(getInitialText());
                 });
}

//==============================================================================
// Send control popup (UiDesign.md §5.9): gain + pan for one send, shown in a
// CallOutBox anchored at the send slot. Both sliders write the send's own
// heap atomics (Track::setSendVolume/setSendPan), so no graph rebuild is
// involved; the 30 Hz timer re-projects the engine state, keeping the popup
// correct when RPC / automation change the send while it is open.

MixerPanel::SendControlPopup::SendControlPopup(int tid, int sidx, MixerPanel& panelOwner)
    : trackId(tid), sendIndex(sidx), owner(panelOwner)
{
    setSize(preferredWidth, preferredHeight);

    // Title: "Send to <target>" — resolves the target name live (targetDisplayName)
    // and re-resolves it every tick in timerCallback, so a rename made while
    // this popup is open updates the title too.
    juce::String targetName = "?";
    if (auto* t = owner.engine.getTrack(trackId))
    {
        const auto targets = t->getSendTargets();
        if (sendIndex >= 0 && sendIndex < (int) targets.size())
            targetName = targetDisplayName(owner.engine, targets[sendIndex]);
    }
    titleLabel.setText(juce::translate("Send to {1}").replace("{1}", targetName),
                       juce::dontSendNotification);
    titleLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontXs, juce::Font::bold));
    titleLabel.setMinimumHorizontalScale(1.0f);
    titleLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textSecondary);
    addAndMakeVisible(titleLabel);

    // Row labels (13px secondary, like the slot text).
    gainLabel.setText(juce::translate("Gain"), juce::dontSendNotification);
    gainLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontXs));
    gainLabel.setMinimumHorizontalScale(1.0f);
    gainLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textSecondary);
    addAndMakeVisible(gainLabel);
    panLabel.setText(juce::translate("Pan"), juce::dontSendNotification);
    panLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontXs));
    panLabel.setMinimumHorizontalScale(1.0f);
    panLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textSecondary);
    addAndMakeVisible(panLabel);

    // Gain slider: the normalized dB position of the mixer fader
    // (normalizedToGain, GainConversions) in horizontal form; the standard
    // LAF's left-growing accent fill is the spec'd horizontal slider (§5.4).
    gainSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    gainSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    gainSlider.setRange(0.0, 1.0, 0.0);
    ProjectManager::attachUndoGesture(gainSlider, owner.projectManager, undoScope);
    gainSlider.onValueChange = [this]
    {
        if (auto* t = owner.engine.getTrack(trackId))
            t->setSendVolume(sendIndex, normalizedToGain((float) gainSlider.getValue()));
    };
    addAndMakeVisible(gainSlider);

    // Pan slider: centred linear slider with the centre tick (same LAF as
    // the mixer pan).
    panLookAndFeel = std::make_unique<PanSliderLookAndFeel>();
    panSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    panSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    panSlider.setRange(-1.0, 1.0, 0.01);
    panSlider.setDoubleClickReturnValue(true, 0.0);
    panSlider.setLookAndFeel(panLookAndFeel.get());
    ProjectManager::attachUndoGesture(panSlider, owner.projectManager, undoScope);
    panSlider.onValueChange = [this]
    {
        if (auto* t = owner.engine.getTrack(trackId))
            t->setSendPan(sendIndex, (float) panSlider.getValue());
    };
    addAndMakeVisible(panSlider);

    // Double-click-editable readouts (same handlers as the mixer's pan/fader
    // readouts, UiDesign.md §8.2).
    gainValue.setEditHandlers(
        [this]
        {
            auto* t = owner.engine.getTrack(trackId);
            return t != nullptr ? UiHelpers::formatFaderValue(t->getSendVolume(sendIndex))
                                : juce::String("-inf");
        },
        [this](const juce::String& text)
        {
            float gain;
            if (!UiHelpers::parseFaderInput(text, gain))
                return false;
            ProjectManager::UndoScope scope(owner.projectManager);
            if (auto* t = owner.engine.getTrack(trackId))
                t->setSendVolume(sendIndex, gain);
            return true;
        });
    addAndMakeVisible(gainValue);
    panValue.setEditHandlers(
        [this]
        {
            auto* t = owner.engine.getTrack(trackId);
            return t != nullptr ? UiHelpers::formatPanValue(t->getSendPan(sendIndex))
                                : juce::String("C");
        },
        [this](const juce::String& text)
        {
            float pan;
            if (!UiHelpers::parsePanInput(text, pan))
                return false;
            ProjectManager::UndoScope scope(owner.projectManager);
            if (auto* t = owner.engine.getTrack(trackId))
                t->setSendPan(sendIndex, pan);
            return true;
        });
    addAndMakeVisible(panValue);

    startTimerHz(30);
}

void MixerPanel::SendControlPopup::resized()
{
    // Compact layout: 8px padding, 20px title row, then two 24px control rows
    // (40px label | slider | 44px readout), 8px gaps.
    auto area = getLocalBounds().reduced(8);
    titleLabel.setBounds(area.removeFromTop(20));
    area.removeFromTop(MixotypeLookAndFeel::space2);

    auto gainRow = area.removeFromTop(24);
    gainLabel.setBounds(gainRow.removeFromLeft(40));
    gainRow.removeFromLeft(MixotypeLookAndFeel::space2);
    gainValue.setBounds(gainRow.removeFromRight(44));
    gainSlider.setBounds(gainRow);
    area.removeFromTop(MixotypeLookAndFeel::space2);

    auto panRow = area.removeFromTop(24);
    panLabel.setBounds(panRow.removeFromLeft(40));
    panRow.removeFromLeft(MixotypeLookAndFeel::space2);
    panValue.setBounds(panRow.removeFromRight(44));
    panSlider.setBounds(panRow);
}

void MixerPanel::SendControlPopup::timerCallback()
{
    // The sliders/readouts are a projection of the engine state (Agents.md
    // §2.4): RPC, automation or the readout editors can change the send while
    // the popup is open, so re-project every tick like the mixer strips do.
    // setValue with dontSendNotification does not fight an in-progress drag:
    // the engine echoes back exactly what the drag wrote (normalizedToGain /
    // gainToNormalized are exact inverses).
    auto* t = owner.engine.getTrack(trackId);
    if (t == nullptr)
        return;
    gainSlider.setValue(gainToNormalized(t->getSendVolume(sendIndex)),
                        juce::dontSendNotification);
    panSlider.setValue(t->getSendPan(sendIndex), juce::dontSendNotification);
    gainValue.updateText(UiHelpers::formatFaderValue(t->getSendVolume(sendIndex)));
    panValue.updateText(UiHelpers::formatPanValue(t->getSendPan(sendIndex)));

    // The title embeds the target's name, which can change (a rename) while
    // the popup is open: re-resolve it with the rest of the projection.
    const auto targets = t->getSendTargets();
    if (sendIndex >= 0 && sendIndex < (int) targets.size())
    {
        const juce::String title = juce::translate("Send to {1}")
                                       .replace("{1}", targetDisplayName(owner.engine,
                                                                          targets[sendIndex]));
        if (titleLabel.getText() != title)
            titleLabel.setText(title, juce::dontSendNotification);
    }
}

void MixerPanel::showSendControlPopup(int trackId, int sendIndex,
                                      const juce::Rectangle<int>& anchorBounds)
{
    // parentComponent is nullptr so the CallOutBox becomes a desktop window:
    // the slots live in scrollable, buffered containers that would clip it.
    auto popup = std::make_unique<SendControlPopup>(trackId, sendIndex, *this);
    juce::CallOutBox::launchAsynchronously(std::move(popup), anchorBounds, nullptr);
}

MixerPanel::TrackStrip::TrackStrip(int trackId_, MixerPanel& panelOwner)
    : trackId(trackId_), owner(panelOwner), insertContainer(trackId_, false, panelOwner),
      sendContainer(*this)
{
    nameLabel.setText(juce::translate("Track"), juce::dontSendNotification);
    nameLabel.setJustificationType(juce::Justification::centred);
    nameLabel.setFont(MixotypeLookAndFeel::uiFont(MixotypeLookAndFeel::fontSm, juce::Font::bold)); // prototype .strip-name 14px Bold (name area 20px, UiDesign.md §6.6)
    nameLabel.setColour(juce::Label::textColourId, juce::Colours::white);
    // The label swallows mouse events, so forward its double-clicks to this
    // strip (which starts the rename; single clicks are not used here).
    nameLabel.addMouseListener(this, false);
    addAndMakeVisible(nameLabel);

    rebuildRoutingItems();
    outputRouting.onChange = [this]
    {
        ProjectManager::UndoScope scope(owner.projectManager);
        if (auto* track = getTrack())
        {
            owner.engine.setTrackOutput(trackId, routingTargetForItemId(outputRouting.getSelectedId()));
            // Re-align the combo to the engine's actual state immediately.
            // The engine rejects invalid destinations silently, so on a
            // rejected change this snaps the display back to the real target.
            lastSyncedTarget = track->getOutputTarget();
            outputRouting.setSelectedId(routingItemIdForTarget(lastSyncedTarget),
                                        juce::dontSendNotification);
        }
    };
    addAndMakeVisible(outputRouting);

    addInsertBtn.onClick = [this] { showFxMenu(); };
    addAndMakeVisible(addInsertBtn);

    addSendBtn.onClick = [this] { owner.showSendMenu(trackId, -1); };
    addAndMakeVisible(addSendBtn);

    setupMuteSoloButtons(*this, owner.projectManager, muteBtn, soloBtn,
                         [this] { return getTrack(); });

    // Working-mode toggle (mono/stereo): the M/S row's third button, only on
    // audio tracks (group / FX / MIDI tracks are always-stereo buses - see
    // Track::setWorkingMode). One undo step per click, like M/S.
    modeBtn.onClick = [this]
    {
        ProjectManager::UndoScope scope(owner.projectManager);
        if (auto* track = getTrack())
            track->setWorkingMode(modeBtn.getToggleState() ? Track::WorkingMode::Stereo
                                                           : Track::WorkingMode::Mono);
    };
    addAndMakeVisible(modeBtn);

    setupListViewport(insertViewport, insertContainer, *this, MixerPanel::scrollBarThickness);
    setupListViewport(sendViewport, sendContainer, *this, MixerPanel::scrollBarThickness);

    insertSplitter = std::make_unique<SplitterBar>(
        [this](const juce::MouseEvent& e)
        { owner.startSplitterDrag(insertViewport.getHeight(), volumeFader.getHeight(), true, e); },
        [this](const juce::MouseEvent& e) { owner.dragSplitter(true, e); },
        [this](const juce::MouseEvent& e) { owner.endSplitterDrag(); });
    addAndMakeVisible(insertSplitter.get());
    sendSplitter = std::make_unique<SplitterBar>(
        [this](const juce::MouseEvent& e)
        { owner.startSplitterDrag(insertViewport.getHeight(), volumeFader.getHeight(), false, e); },
        [this](const juce::MouseEvent& e) { owner.dragSplitter(false, e); },
        [this](const juce::MouseEvent& e) { owner.endSplitterDrag(); });
    addAndMakeVisible(sendSplitter.get());

    MixerPanel::setupFaderAndPan(*this, owner.projectManager, volumeFader, panSlider,
                                 panValueLabel, faderValueLabel,
                                 faderMeterLookAndFeel, panSliderLookAndFeel, undoScope,
                                 [this] { return getTrack(); });
}

Track* MixerPanel::TrackStrip::getTrack() const
{
    return owner.engine.getTrack(trackId);
}

MixerPanel::TrackStrip::~TrackStrip()
{
    // Detach the mouse listener from the label before this strip dies (the
    // label is a member, destroyed after the destructor body).
    nameLabel.removeMouseListener(this);
}

void MixerPanel::TrackStrip::mouseDoubleClick(const juce::MouseEvent& e)
{
    // Only double-clicks on the name area start a rename; everything else in
    // the strip is covered by its own child components (combos, sliders...).
    if (e.eventComponent == &nameLabel)
        startRename();
}

void MixerPanel::TrackStrip::mouseDown(const juce::MouseEvent& e)
{
    // Blank-area clicks (the background where no widget sits: the section
    // label rows, the level-meter column, the margins, the name area - the
    // strip's controls handle their own clicks). Left-click selects the
    // track, synced to the arrangement view / track list via onTrackClicked
    // (UiDesign.md §8.2; Ctrl+click toggles it in the multi-track
    // selection); right-click pops the same track context menu as
    // the track list rows (UiHelpers::showTrackContextMenu, UiDesign.md
    // §6.4/§6.6): the new track is inserted below this strip's track.
    // Capture the panel, not this strip: rebuildStrips destroys every strip,
    // including this one, so the callback must go through the panel.
    if (e.eventComponent != this && e.eventComponent != &nameLabel)
        return;

    if (e.mods.isRightButtonDown())
    {
        // Right-clicking a strip OUTSIDE the selection collapses the
        // selection to it first, so the menu always acts on what the user
        // sees selected (a right-clicked multi-selection offers deleting
        // every selected track).
        if (!owner.isTrackSelected(trackId) && owner.onTrackClicked)
            owner.onTrackClicked(trackId, false);
        UiHelpers::showTrackContextMenu(owner.engine, owner.projectManager, trackId, e,
                                        owner.automationDeleteWindow,
                                        [panel = &owner](Track* created)
        {
            if (created != nullptr)
                panel->rebuildStrips();
        },
                                        owner.getSelectedTracks());
        return;
    }

    // Left-click selects the track; Ctrl toggles it in the multi-selection
    // (the arrangement view computes the new selection).
    if (owner.onTrackClicked) owner.onTrackClicked(trackId, e.mods.isCtrlDown());
}

void MixerPanel::TrackStrip::startRename()
{
    if (renameOverlay.isEditing())
        return;

    if (auto* track = getTrack())
        renameOverlay.show(*this, nameLabel.getBounds(), track->getName(),
                           nameLabel.getFont(),
                           [this](const juce::String& newName)
        {
            if (auto* t = getTrack())
            {
                if (newName != t->getName())
                {
                    ProjectManager::UndoScope scope(owner.projectManager);
                    t->setName(newName);
                }
                nameLabel.setText(t->getName(), juce::dontSendNotification);
            }
        });
}

void MixerPanel::TrackStrip::rebuildRoutingItems()
{
    // Destinations: <None> (-2), the master bus (-1), then every group/FX
    // track in track id order. The list is rebuilt only when this set
    // changed; the combo is otherwise left untouched so an open popup or
    // pending selection survives.
    std::vector<int> targets = { -2, -1 };
    for (auto* t : owner.engine.getAllTracks())
        if (t->getType() == Track::Type::Group || t->getType() == Track::Type::FX)
            targets.push_back(t->getId());

    if (targets != routingTargets)
    {
        routingTargets = std::move(targets);
        outputRouting.clear(juce::dontSendNotification);
        outputRouting.addItem(juce::translate("<None>"), 1);
        outputRouting.addItem(juce::translate("Master"), 2);
        for (int i = 2; i < (int) routingTargets.size(); ++i)
            outputRouting.addItem(owner.engine.getTrack(routingTargets[i])->getName(), i + 1);

        // Restore the selection after the rebuild (clear() drops it); do not
        // re-enter onChange.
        lastSyncedTarget = -2; // force the sync below to re-apply
        return;
    }

    // Same destination set, but a group track's name may have changed (rename
    // via the track list / mixer / RPC / undo): refresh the item texts in
    // place so every strip's combo shows the current name. changeItemText
    // leaves the selection and any open popup untouched.
    for (int i = 2; i < (int) routingTargets.size(); ++i)
    {
        const auto name = owner.engine.getTrack(routingTargets[i])->getName();
        if (outputRouting.getItemText(i) != name)
            outputRouting.changeItemText(i + 1, name);
    }
}

void MixerPanel::TrackStrip::refreshTexts()
{
    nameLabel.setText(juce::translate("Track"), juce::dontSendNotification);
    repaint(); // the "INSERT" / "SENDS" section headers are drawn in paint()
    // Force the routing combo to rebuild its translated items ("<None>" /
    // "Master"): rebuildRoutingItems only rebuilds when the destination set
    // changes, so its cache is cleared first (the rebuild path re-arms the
    // selection sync, which re-asserts on the next 30 Hz tick).
    routingTargets.clear();
    rebuildRoutingItems();
}

int MixerPanel::TrackStrip::routingItemIdForTarget(int target) const
{
    for (int i = 0; i < (int) routingTargets.size(); ++i)
        if (routingTargets[i] == target)
            return i + 1;
    return 0; // no matching item (e.g. stale target): combo shows nothing
}

int MixerPanel::TrackStrip::routingTargetForItemId(int itemId) const
{
    // The combo's items mirror routingTargets 1:1, so an out-of-range id is
    // unreachable; fall back to master (-1) as a safe non-destructive default.
    jassert(itemId > 0 && itemId <= (int) routingTargets.size());
    if (itemId <= 0 || itemId > (int) routingTargets.size())
        return -1;
    return routingTargets[itemId - 1];
}

void MixerPanel::TrackStrip::paint(juce::Graphics& g)
{
    auto* track = getTrack();
    if (track == nullptr)
        return;

    // Selected-track highlight (UiDesign.md §8.2): the strip of the selected
    // track gets a brighter, faintly accent-tinted background — the same
    // accent-derived selection language as the track list's selected row.
    const bool isSelected = owner.isTrackSelected(trackId);

    // Strip background (prototype .track-strip): panel colour.
    const auto colors = track->getColors();
    const bool isMuted = track->isMuted();
    g.fillAll(isSelected ? MixotypeLookAndFeel::selectedStripColour()
                         : MixotypeLookAndFeel::panelColour);

    // Name area (bottom 24px, matching nameLabel's bounds in resized): painted
    // with the track's own colour, like the colour bar in the track list
    // (prototype .strip-name: track-colour background). 24px fits a 14px Bold
    // track name (scales with the font scale; UiDesign.md §6.6).
    g.setColour(isMuted ? colors.muted : colors.base);
    g.fillRect(juce::Rectangle<int>(0, getHeight() - MixerPanel::nameAreaHeight, getWidth(), MixerPanel::nameAreaHeight));

    // Track-type icon (UiDesign.md §7.5) centred above the name bar, in the
    // same colour as the bar (the muted variant when the track is muted) so
    // the strip's identity reads as one unit.
    if (!typeIconArea.isEmpty())
    {
        UiHelpers::drawTrackTypeIcon(g, typeIconArea.withSizeKeepingCentre(
            MixotypeLookAndFeel::trackTypeIconSize, MixotypeLookAndFeel::trackTypeIconSize).toFloat(),
            track->getType(), isMuted ? colors.muted : colors.base);
    }

    // Section label (prototype .section-label): 13px monospace SemiBold,
    // secondary colour (UiDesign.md §5.9).
    g.setColour(MixotypeLookAndFeel::textSecondary);
    g.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontXs, juce::Font::bold));
    g.drawText(juce::translate("INSERT"), insertLabelArea, juce::Justification::centredLeft);
    g.drawText(juce::translate("SENDS"), sendsLabelArea, juce::Justification::centredLeft);

    drawMeter(g);
}

void MixerPanel::TrackStrip::updateMeter()
{
    if (auto* track = getTrack())
    {
        meterLevelL = decayPeak(meterLevelL, track->getOutputPeakL());
        meterLevelR = decayPeak(meterLevelR, track->getOutputPeakR());
    }
}

void MixerPanel::TrackStrip::drawMeter(juce::Graphics& g)
{
    // Level meter LEFT of the fader (UiDesign.md §6.6): a fixed-width column
    // with the same height as the fader area, carved out of it in resized().
    // A stereo track splits it into two L/R bars (one per channel); a mono
    // track's two channels carry the same placed signal, so it shows a single
    // bar at the louder side.
    if (auto* track = getTrack())
    {
        if (track->getWorkingMode() == Track::WorkingMode::Stereo)
        {
            // Split the 12px column into two equal halves, flush against
            // each other - the two channels' bars touch (UiDesign.md §6.6/
            // §8.2). No horizontal inset on the halves (hInset 0): reduced()
            // would inset each half on both sides and reopen a 2px gap
            // between them.
            const int halfW = meterArea.getWidth() / 2;
            const auto leftBar = meterArea.withWidth(halfW);
            const auto rightBar = meterArea.withLeft(meterArea.getX() + halfW)
                                           .withRight(meterArea.getRight());
            // Both halves anchor their scale labels at the FULL column's
            // right edge — the halves' own right edges differ, and a label
            // there would drift onto the other half's bar.
            const float labelRightX = meterLabelColumnRight(meterArea);
            drawPeakMeter(g, meterLevelL, leftBar, 0, labelRightX);
            drawPeakMeter(g, meterLevelR, rightBar, 0, labelRightX);
            return;
        }
    }
    drawPeakMeter(g, juce::jmax(meterLevelL, meterLevelR), meterArea, 1,
                  meterLabelColumnRight(meterArea));
}

void MixerPanel::TrackStrip::resized()
{
    // Fixed-width strip (UiDesign.md §6.6), top to bottom:
    // routing combo 24px → INSERT section (20px label row + slot list) →
    // splitter → SENDS section → splitter → M/S 28px → pan 22px + readout
    // 20px → fader (remaining height; the level meter is fused into the
    // fader area) → readout 20px → name area 24px at the bottom. The name
    // area / label rows scale up with the font scale (UiDesign.md §3.2).
    auto area = getLocalBounds();

    // Reserve the bottom block first so the sections above keep their fixed
    // heights: the track-type icon row (UiDesign.md §7.5) sits above the name
    // bar — 2px above the icon, 4px below it (its bottom margin, §6.6).
    nameLabel.setBounds(area.removeFromBottom(MixerPanel::nameAreaHeight));
    area.removeFromBottom(MixotypeLookAndFeel::space1);
    typeIconArea = area.removeFromBottom(MixerPanel::trackTypeIconRowHeight);
    area.removeFromBottom(2);

    outputRouting.setBounds(area.removeFromTop(24).reduced(4, 1)); // §5.7 routing combo 24px
    area.removeFromTop(2);

    // "INSERT" label row: text on the left, the transparent "+" add button
    // right-aligned in the same row (label height, no background).
    auto labelRow = area.removeFromTop(labelHeight);
    insertLabelArea = labelRow.reduced(4, 0);
    addInsertBtn.setBounds(labelRow.removeFromRight(18).reduced(2, 2));
    area.removeFromTop(2);

    // Height budget (shared with the master strip, see
    // computeStripHeightBudget): the fader keeps its minimum at any panel
    // height, then pan/mutes/send label/splitters are fixed, and the
    // insert/send lists take what is left (sends at most 2 rows by default).
    // The splitter bars let the user redistribute: the insert splitter moves
    // height between the two lists, the send splitter moves height between
    // the send list and the fader (mutes/pan stay fixed).
    const auto budget = MixerPanel::computeStripHeightBudget(area.getHeight(),
                                                             owner.userInsertH,
                                                             owner.userFaderH);

    insertViewport.setBounds(area.removeFromTop(budget.insertViewH));
    insertSplitter->setBounds(area.removeFromTop(MixerPanel::splitterThickness));

    auto sendLabelRow = area.removeFromTop(labelHeight);
    sendsLabelArea = sendLabelRow.reduced(4, 0);
    addSendBtn.setBounds(sendLabelRow.removeFromRight(18).reduced(2, 2));
    area.removeFromTop(2);

    sendViewport.setBounds(area.removeFromTop(budget.postViewH));
    sendSplitter->setBounds(area.removeFromTop(MixerPanel::splitterThickness));

    auto mutesArea = area.removeFromTop(mutesHeight);
    muteBtn.setBounds(mutesArea.removeFromLeft(mutesArea.getWidth() / 3).reduced(2));
    soloBtn.setBounds(mutesArea.removeFromLeft(mutesArea.getWidth() / 2).reduced(2));
    // The mode toggle fills the last third on audio tracks; group / FX /
    // MIDI tracks hide it (their M/S buttons then take the whole row).
    if (auto* track = getTrack())
    {
        modeBtn.setBounds(mutesArea.reduced(2));
        modeBtn.setVisible(track->getType() == Track::Type::Audio);
    }

    panSlider.setBounds(area.removeFromTop(panHeight).reduced(4, 2));
    panValueLabel.setBounds(area.removeFromTop(MixerPanel::readoutHeight).reduced(2, 0));

    // Fader area: a fixed-width level-meter column on the left (painted in
    // drawMeter), the fader on the right (UiDesign.md §6.6). The gap before
    // the meter keeps breathing room off the strip's left edge. The fader
    // readout sits inside the fader area's bottom edge, flush under the fader
    // travel (the travel shrinks by the readout row so the thumb, whose
    // bottom stop is -inf, never covers the text), aligned with the fader
    // column.
    auto faderArea = area.reduced(4, 2);
    faderArea.removeFromLeft(MixotypeLookAndFeel::mixerMeterLeftGap);
    meterArea = faderArea.removeFromLeft(MixotypeLookAndFeel::mixerMeterWidth);
    volumeFader.setBounds(faderArea.withTrimmedBottom(MixerPanel::readoutHeight));
    faderValueLabel.setBounds(faderArea.withY(faderArea.getBottom() - MixerPanel::readoutHeight)
                                      .withHeight(MixerPanel::readoutHeight));

    // --- insert list content (all plugins; scrolls when space is short) ---
    insertSlots.clear();
    if (auto* track = getTrack())
    {
        const int numPlugins = track->getNumPlugins();
        for (int i = 0; i < numPlugins; ++i)
        {
            auto slot = std::make_unique<InsertSlot>(i, trackId, owner, &insertContainer);
            auto* plugin = track->getPlugin(i);
            if (plugin)
                slot->pluginNameLabel.setText(plugin->getName(), juce::dontSendNotification);
            slot->pluginInstance = plugin;
            slot->bypassBtn.setToggleState(track->isPluginBypassed(i), juce::dontSendNotification);
            insertContainer.addAndMakeVisible(slot.get());
            insertSlots.add(std::move(slot));
        }
    }

    const int insertContentH = insertSlots.size() * rowPitch;
    // The container fills the visible viewport height even with few slots:
    // its blank space is the drop zone for plugin-browser drags (a
    // zero-height container would not be hit-testable — same rule as the
    // send section's SendSlotList).
    const int insertListH = juce::jmax(insertContentH, insertViewport.getHeight());
    // The bar is always shown, so the content must stay clear of its track.
    const int insertListW = juce::jmax(0, insertViewport.getWidth() - MixerPanel::scrollBarThickness);
    insertContainer.setBounds(0, 0, insertListW, insertListH);
    layoutSlotList(insertSlots, insertListW, rowPitch, slotHeight);

    // --- sends list content (one slot per configured send) ---
    rebuildSendSlots();
    const int sendContentH = sendSlots.size() * rowPitch;
    // The container fills the visible viewport height even with few sends:
    // its blank space is the drop zone that creates an FX track from a
    // dragged effect (a zero-height container would not be hit-testable).
    const int sendListH = juce::jmax(sendContentH, sendViewport.getHeight());
    const int sendListW = juce::jmax(0, sendViewport.getWidth() - MixerPanel::scrollBarThickness);
    sendContainer.setBounds(0, 0, sendListW, sendListH);
    layoutSlotList(sendSlots, sendListW, rowPitch, slotHeight);

    // Force the bars to redraw after a layout pass: their visibility/range
    // updates alone do not always schedule a repaint, leaving them invisible.
    insertViewport.getVerticalScrollBar().repaint();
    sendViewport.getVerticalScrollBar().repaint();
}

void MixerPanel::TrackStrip::updateFromTrack()
{
    auto* track = getTrack();
    if (track == nullptr)
        return;

    volumeFader.setValue(gainToNormalized(track->getVolume()), juce::dontSendNotification);
    panSlider.setValue(track->getPan(), juce::dontSendNotification);
    muteBtn.setToggleState(track->isMuted(), juce::dontSendNotification);
    // The solo button shows the effective solo (own flag + routing
    // propagation), so a soloed track's output chain lights up too.
    soloBtn.setToggleState(track->isEffectivelySoloed(), juce::dontSendNotification);
    // Working mode: a projection of the engine state like M/S (the mode can
    // change through the track list, RPC or undo/redo).
    modeBtn.setToggleState(track->getWorkingMode() == Track::WorkingMode::Stereo,
                           juce::dontSendNotification);
    // Value readouts are a projection of the engine too: pan/volume can
    // change through RPC, automation or a readout edit, so re-format the
    // text from the engine every tick (the overlay editor, a separate child,
    // is not disturbed).
    panValueLabel.updateText(UiHelpers::formatPanValue(track->getPan()));
    faderValueLabel.updateText(UiHelpers::formatFaderValue(track->getVolume()));

    // Bypass state can change through other paths than the button itself
    // (the insert-slot right-click menu, RPC commands, the FX menu), so each
    // slot's button must be re-synced from the engine every tick - the button
    // is a projection of the engine state, not an independent copy.
    for (int i = 0; i < insertSlots.size(); ++i)
        resyncToggle(insertSlots[i]->bypassBtn, track->isPluginBypassed(i));

    // Same projection rule for the send LEDs: mute can change through RPC,
    // automation or the send-control popup, so each LED is re-synced from the
    // engine every tick. The slot label shows the send's target name, which
    // can change (a rename) without the send set changing: re-resolve it too.
    const auto sendTargets = track->getSendTargets();
    for (int i = 0; i < sendSlots.size(); ++i)
    {
        resyncToggle(sendSlots[i]->sendLed, track->isSendMuted(i));

        const juce::String targetName = i < (int) sendTargets.size()
                                            ? targetNameFor(sendTargets[i]) : "?";
        if (sendSlots[i]->sendLabel.getText() != targetName)
            sendSlots[i]->sendLabel.setText(targetName, juce::dontSendNotification);
    }

    nameLabel.setText(track->getName(), juce::dontSendNotification);

    // Keep the routing combo in sync: refresh its item list only when the set
    // of destinations changed. The selection is only re-applied when the
    // engine's target differs from the last synced one - otherwise a choice
    // the user just made in the popup would be overwritten by this 30 Hz loop
    // before the combo's asynchronous onChange has had a chance to apply it.
    rebuildRoutingItems();
    const int engineTarget = track->getOutputTarget();
    if (engineTarget != lastSyncedTarget)
    {
        lastSyncedTarget = engineTarget;
        outputRouting.setSelectedId(routingItemIdForTarget(engineTarget),
                                    juce::dontSendNotification);
    }

    // The chain changed (a plugin was added/removed/moved while the strip was
    // visible): flag the panel to rebuild this strip AFTER its timer loop has
    // finished. Rebuilding here would destroy this strip mid-iteration
    // (use-after-free). Move up/down swaps instances without changing the
    // count, so the per-slot instance pointers are compared as well.
    bool chainChanged = insertSlots.size() != track->getNumPlugins();
    for (int i = 0; i < insertSlots.size() && !chainChanged; ++i)
        chainChanged = (insertSlots[i]->pluginInstance != track->getPlugin(i));
    if (chainChanged || sendSlots.size() != track->getNumSends())
        needsRebuild = true;
}

void MixerPanel::TrackStrip::rebuildSendSlots()
{
    sendSlots.clear();
    auto* track = getTrack();
    if (track == nullptr)
        return;

    const auto targets = track->getSendTargets();
    for (int i = 0; i < (int) targets.size(); ++i)
    {
        auto slot = std::make_unique<SendSlot>(i, trackId, owner);
        slot->setTargetName(targetNameFor(targets[i]));
        sendContainer.addAndMakeVisible(slot.get());
        sendSlots.add(std::move(slot));
    }
}

juce::String MixerPanel::TrackStrip::targetNameFor(int target) const
{
    return targetDisplayName(owner.engine, target);
}

void MixerPanel::TrackStrip::showFxMenu()
{
    // The "+" button pops the plugin browser (shared panel logic) to add a
    // plugin to this track's pre-fader chain.
    owner.showPluginBrowserFor(trackId, addInsertBtn.getScreenBounds(), false);
}

//==============================================================================

MixerPanel::MasterStrip::MasterStrip(MixerPanel& panelOwner)
    : owner(panelOwner), preContainer(Engine::masterTrackId, false, panelOwner),
      postContainer(Engine::masterTrackId, true, panelOwner)
{
    nameLabel.setText(juce::translate("Master"), juce::dontSendNotification);
    nameLabel.setJustificationType(juce::Justification::centred);
    nameLabel.setFont(MixotypeLookAndFeel::uiFont(MixotypeLookAndFeel::fontSm, juce::Font::bold));
    nameLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textOnAccent()); // prototype .master-strip .strip-name
    addAndMakeVisible(nameLabel);

    addPreBtn.onClick = [this] { showFxMenu(false); };
    addAndMakeVisible(addPreBtn);
    addPostBtn.onClick = [this] { showFxMenu(true); };
    addAndMakeVisible(addPostBtn);

    setupListViewport(preViewport, preContainer, *this, MixerPanel::scrollBarThickness);
    setupListViewport(postViewport, postContainer, *this, MixerPanel::scrollBarThickness);

    // Splitter bars, same roles as the track strips' insert/send splitters:
    // the insert splitter redistributes height between the pre- and post-
    // fader lists, the post splitter moves height between the post-fader
    // list and the fader below. Both drive the shared panel-level heights,
    // so all channels stay aligned.
    insertSplitter = std::make_unique<SplitterBar>(
        [this](const juce::MouseEvent& e)
        { owner.startSplitterDrag(preViewport.getHeight(), volumeFader.getHeight(), true, e); },
        [this](const juce::MouseEvent& e) { owner.dragSplitter(true, e); },
        [this](const juce::MouseEvent& e) { owner.endSplitterDrag(); });
    addAndMakeVisible(insertSplitter.get());
    postSplitter = std::make_unique<SplitterBar>(
        [this](const juce::MouseEvent& e)
        { owner.startSplitterDrag(preViewport.getHeight(), volumeFader.getHeight(), false, e); },
        [this](const juce::MouseEvent& e) { owner.dragSplitter(false, e); },
        [this](const juce::MouseEvent& e) { owner.endSplitterDrag(); });
    addAndMakeVisible(postSplitter.get());

    setupMuteSoloButtons(*this, owner.projectManager, muteBtn, soloBtn,
                         [this] { return owner.engine.getTrack(Engine::masterTrackId); });

    MixerPanel::setupFaderAndPan(*this, owner.projectManager, volumeFader, panSlider,
                                 panValueLabel, faderValueLabel,
                                 faderMeterLookAndFeel, panSliderLookAndFeel, undoScope,
                                 [this] { return owner.engine.getTrack(Engine::masterTrackId); });
}

void MixerPanel::MasterStrip::paint(juce::Graphics& g)
{
    // Unified with the track strips: same panel background; only the name bar
    // is accent-coloured to mark the master's identity (UiDesign.md §6.6).
    g.fillAll(MixotypeLookAndFeel::panelColour);
    g.setColour(MixotypeLookAndFeel::accentColour);
    g.fillRect(juce::Rectangle<int>(0, getHeight() - MixerPanel::nameAreaHeight, getWidth(), MixerPanel::nameAreaHeight));

    // Track-type icon (UiDesign.md §7.5) centred above the accent name bar,
    // in the same accent colour. The master is a Group-typed track
    // (Engine::masterTrackId), so it shows the group glyph like any other
    // group strip.
    if (!typeIconArea.isEmpty())
    {
        if (auto* master = owner.engine.getTrack(Engine::masterTrackId))
        {
            UiHelpers::drawTrackTypeIcon(g, typeIconArea.withSizeKeepingCentre(
                MixotypeLookAndFeel::trackTypeIconSize, MixotypeLookAndFeel::trackTypeIconSize).toFloat(),
                master->getType(), MixotypeLookAndFeel::accentColour);
        }
    }

    // Section labels (prototype .section-label): 13px monospace SemiBold,
    // secondary colour (UiDesign.md §5.9).
    g.setColour(MixotypeLookAndFeel::textSecondary);
    g.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontXs, juce::Font::bold));
    g.drawText(juce::translate("INSERT"), preLabelArea, juce::Justification::centredLeft);
    g.drawText(juce::translate("POST-FADER"), postLabelArea, juce::Justification::centredLeft);

    drawMeter(g);
}

void MixerPanel::MasterStrip::refreshTexts()
{
    nameLabel.setText(juce::translate("Master"), juce::dontSendNotification);
    repaint(); // the "INSERT" / "POST-FADER" section headers are drawn in paint()
}

void MixerPanel::MasterStrip::updateMeter()
{
    meterLevelL = decayPeak(meterLevelL, owner.engine.getMasterPeakL());
    meterLevelR = decayPeak(meterLevelR, owner.engine.getMasterPeakR());
}

void MixerPanel::MasterStrip::drawMeter(juce::Graphics& g)
{
    // Level meter LEFT of the fader, same as the track strips: a fixed-width
    // column with the same height as the fader area (resized() carved it out).
    // The master bus is always stereo, so it always splits into two equal
    // L/R halves, flush against each other - no horizontal inset, so the
    // two channels' bars touch (UiDesign.md §6.6/§8.2).
    const int halfW = meterArea.getWidth() / 2;
    const auto leftBar = meterArea.withWidth(halfW);
    const auto rightBar = meterArea.withLeft(meterArea.getX() + halfW)
                                   .withRight(meterArea.getRight());
    // Both halves anchor their scale labels at the FULL column's right edge
    // (see TrackStrip::drawMeter for why).
    const float labelRightX = meterLabelColumnRight(meterArea);
    drawPeakMeter(g, meterLevelL, leftBar, 0, labelRightX);
    drawPeakMeter(g, meterLevelR, rightBar, 0, labelRightX);
}

void MixerPanel::MasterStrip::resized()
{
    // Master strip (UiDesign.md §6.6), top to bottom: INSERT section (20px
    // label row + pre-fader slot list) → splitter → POST-FADER section (20px
    // label row + post-fader slot list) → splitter → M/S 28px → pan 22px +
    // readout 20px → fader (remaining, min 130px) with the level meter column
    // on its left → readout 20px → accent name bar 24px at the bottom. The
    // POST-FADER section sits where the track strips' send section sits, and
    // the two splitter bars behave the same (computeStripHeightBudget +
    // panel-level userInsertH/userFaderH), so the master's section heights
    // track the other channels' layout. No routing combo and no sends: the
    // master is the terminal output.
    auto area = getLocalBounds();

    // Same bottom block as the track strips: icon row above the name bar
    // (UiDesign.md §7.5), then the fader area.
    nameLabel.setBounds(area.removeFromBottom(MixerPanel::nameAreaHeight));
    area.removeFromBottom(MixotypeLookAndFeel::space1);
    typeIconArea = area.removeFromBottom(MixerPanel::trackTypeIconRowHeight);
    area.removeFromBottom(2);

    auto insertLabelRow = area.removeFromTop(labelHeight);
    preLabelArea = insertLabelRow.reduced(4, 0);
    addPreBtn.setBounds(insertLabelRow.removeFromRight(18).reduced(2, 2));
    area.removeFromTop(2);

    // Same height budget as the track strips: fader keeps its minimum, then
    // the post-fader list defaults to 2 rows, and the pre-fader list takes
    // the rest (computeStripHeightBudget, panel-level splitter values).
    const auto budget = MixerPanel::computeStripHeightBudget(area.getHeight(),
                                                             owner.userInsertH,
                                                             owner.userFaderH);

    preViewport.setBounds(area.removeFromTop(budget.insertViewH));
    insertSplitter->setBounds(area.removeFromTop(MixerPanel::splitterThickness));

    auto postLabelRow = area.removeFromTop(labelHeight);
    postLabelArea = postLabelRow.reduced(4, 0);
    addPostBtn.setBounds(postLabelRow.removeFromRight(18).reduced(2, 2));
    area.removeFromTop(2);

    postViewport.setBounds(area.removeFromTop(budget.postViewH));
    postSplitter->setBounds(area.removeFromTop(MixerPanel::splitterThickness));

    auto mutesArea = area.removeFromTop(mutesHeight);
    muteBtn.setBounds(mutesArea.removeFromLeft(mutesArea.getWidth() / 2).reduced(2));
    soloBtn.setBounds(mutesArea.reduced(2));

    panSlider.setBounds(area.removeFromTop(panHeight).reduced(4, 2));
    panValueLabel.setBounds(area.removeFromTop(MixerPanel::readoutHeight).reduced(2, 0));

    // Fader area: level-meter column on the left, fader on the right. The
    // gap before the meter keeps breathing room off the strip's left edge.
    // The fader readout sits inside the fader area's bottom edge, flush under
    // the fader travel (the travel shrinks so the thumb never covers it).
    auto faderArea = area.reduced(4, 2);
    faderArea.removeFromLeft(MixotypeLookAndFeel::mixerMeterLeftGap);
    meterArea = faderArea.removeFromLeft(MixotypeLookAndFeel::mixerMeterWidth);
    volumeFader.setBounds(faderArea.withTrimmedBottom(MixerPanel::readoutHeight));
    faderValueLabel.setBounds(faderArea.withY(faderArea.getBottom() - MixerPanel::readoutHeight)
                                      .withHeight(MixerPanel::readoutHeight));

    // --- pre-fader slot list (all plugins; scrolls when space is short) ---
    rebuildPreSlots();
    const int preContentH = preSlots.size() * rowPitch;
    const int preListW = juce::jmax(0, preViewport.getWidth() - MixerPanel::scrollBarThickness);
    // The container fills the visible viewport height even with few slots:
    // its blank space is the drop zone for plugin-browser drags (a
    // zero-height container would not be hit-testable — same rule as the
    // send section's SendSlotList).
    preContainer.setBounds(0, 0, preListW, juce::jmax(preContentH, preViewport.getHeight()));
    layoutSlotList(preSlots, preListW, rowPitch, slotHeight);

    // --- post-fader slot list ---
    rebuildPostSlots();
    const int postContentH = postSlots.size() * rowPitch;
    const int postListW = juce::jmax(0, postViewport.getWidth() - MixerPanel::scrollBarThickness);
    postContainer.setBounds(0, 0, postListW, juce::jmax(postContentH, postViewport.getHeight()));
    layoutSlotList(postSlots, postListW, rowPitch, slotHeight);

    // Force the bars to redraw after a layout pass (their visibility/range
    // updates alone do not always schedule a repaint).
    preViewport.getVerticalScrollBar().repaint();
    postViewport.getVerticalScrollBar().repaint();
}

void MixerPanel::MasterStrip::refreshFromEngine()
{
    auto* master = owner.engine.getTrack(Engine::masterTrackId);
    if (master == nullptr)
        return;

    volumeFader.setValue(gainToNormalized(master->getVolume()), juce::dontSendNotification);
    panSlider.setValue(master->getPan(), juce::dontSendNotification);
    muteBtn.setToggleState(master->isMuted(), juce::dontSendNotification);
    soloBtn.setToggleState(master->isSoloed(), juce::dontSendNotification);
    // Value readouts are a projection of the engine (see updateFromTrack).
    panValueLabel.updateText(UiHelpers::formatPanValue(master->getPan()));
    faderValueLabel.updateText(UiHelpers::formatFaderValue(master->getVolume()));

    // Bypass state can change through other paths than the button itself
    // (slot right-click menu, RPC commands, the FX menu), so each slot's
    // button must be re-synced from the engine every tick - the button is a
    // projection of the engine state, not an independent copy.
    for (int i = 0; i < preSlots.size(); ++i)
        resyncToggle(preSlots[i]->bypassBtn, master->isPluginBypassed(i));
    for (int i = 0; i < postSlots.size(); ++i)
        resyncToggle(postSlots[i]->bypassBtn, master->isPostFaderPluginBypassed(i));

    // The chains changed (plugin added/removed/moved while the strip was
    // visible): flag the panel to rebuild this strip AFTER its timer loop has
    // finished (rebuilding here would destroy this strip mid-iteration).
    // Move up/down swaps instances without changing the count, so the
    // per-slot instance pointers are compared as well.
    bool chainChanged = preSlots.size() != master->getNumPlugins();
    for (int i = 0; i < preSlots.size() && !chainChanged; ++i)
        chainChanged = (preSlots[i]->pluginInstance != master->getPlugin(i));
    if (!chainChanged)
    {
        chainChanged = postSlots.size() != master->getNumPostFaderPlugins();
        for (int i = 0; i < postSlots.size() && !chainChanged; ++i)
            chainChanged = (postSlots[i]->pluginInstance != master->getPostFaderPlugin(i));
    }
    needsRebuild = chainChanged;
}

void MixerPanel::MasterStrip::rebuildPreSlots()
{
    rebuildPluginList(preSlots, preContainer, false);
}

void MixerPanel::MasterStrip::rebuildPostSlots()
{
    rebuildPluginList(postSlots, postContainer, true);
}

void MixerPanel::MasterStrip::rebuildPluginList(juce::OwnedArray<InsertSlot>& slots,
                                                InsertSlotList& container, bool postFader)
{
    slots.clear();
    auto* master = owner.engine.getTrack(Engine::masterTrackId);
    if (master == nullptr)
        return;

    const int count = postFader ? master->getNumPostFaderPlugins() : master->getNumPlugins();
    for (int i = 0; i < count; ++i)
    {
        auto slot = std::make_unique<InsertSlot>(i, Engine::masterTrackId, owner, &container,
                                                 postFader);
        if (auto* plugin = postFader ? master->getPostFaderPlugin(i) : master->getPlugin(i))
            slot->pluginNameLabel.setText(plugin->getName(), juce::dontSendNotification);
        slot->pluginInstance = postFader ? master->getPostFaderPlugin(i) : master->getPlugin(i);
        resyncToggle(slot->bypassBtn, postFader ? master->isPostFaderPluginBypassed(i)
                                                : master->isPluginBypassed(i));
        container.addAndMakeVisible(slot.get());
        slots.add(std::move(slot));
    }
}

void MixerPanel::MasterStrip::showFxMenu(bool postFader)
{
    const auto anchor = postFader ? addPostBtn.getScreenBounds()
                                  : addPreBtn.getScreenBounds();
    owner.showPluginBrowserFor(Engine::masterTrackId, anchor, postFader);
}
