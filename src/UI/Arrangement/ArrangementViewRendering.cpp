// Rendering half of the arrangement view: every draw* method paints the
// timeline content (ruler, lanes, clips, waveforms, automation envelopes,
// loop region). Split out of ArrangementView.cpp so the view's core file
// stays focused on state, layout and interaction dispatch.
#include "ArrangementView.h"
#include "../MixotypeLookAndFeel.h"
#include "../UiHelpers.h"
#include <algorithm>
#include <cmath>

ArrangementView::RulerTickPositions ArrangementView::computeRulerTickPositions(int contentWidth) const
{
    // The exact tick positions drawRuler paints, computed once per paint and
    // shared with the lane grid so the two can never drift apart. The
    // density rules live here only: in bars mode the bar labels step by
    // powers of two to keep adjacent labels >= 40px apart (the same spacing
    // as the old bars/time auto-switch threshold, so numbers never overlap);
    // beat ticks appear only while beats are >= 16px wide and unlabelled-bar
    // ticks only while bars are >= 8px wide (below that, lines would blur
    // into noise); in time mode the step is the smallest 1/2/5×10^k seconds
    // keeping labels >= ~80px apart (a largest-step-below-target selection
    // could crowd labels together between table steps).
    RulerTickPositions ticks;
    const double sampleRate = engine.getEffectiveSampleRate();

    // Bar/beat grid from the BPM and time signature
    const double beatSamples = samplesPerBeat();
    const int num = engine.getTimeSignatureNum();
    const int den = juce::jmax(1, engine.getTimeSignatureDen());
    const double beatsPerBar = 4.0 * num / den; // in quarter-note beats
    const double barSamples = beatsPerBar * beatSamples;
    const double rightEdgeSample = xToSample((float) contentWidth);

    if (timebase == Timebase::Bars)
    {
        // Iterate bar INDEXES (not accumulated sample times): bar n starts at
        // n * barSamples, so the number always equals index + 1 - the old
        // "increment per drawn bar" labelling drifted by one once the first
        // bar scrolled out of view (its label was skipped, so the second bar
        // inherited "1").
        const double barWidth = barSamples / samplesPerPixel;
        int labelStep = 1;
        while ((double) labelStep * barWidth < 40.0)
            labelStep *= 2;

        const bool showBeats = beatSamples / samplesPerPixel >= 16.0;
        const bool showShortTicks = barWidth >= 8.0;
        const juce::int64 firstBarIdx = juce::jmax<juce::int64>(0,
            (juce::int64) (viewStart / barSamples));
        const juce::int64 lastBarIdx = juce::jmax<juce::int64>(firstBarIdx,
            (juce::int64) (rightEdgeSample / barSamples) + 1);

        // Labelled bars: every labelStep-th bar gets a number + 12px tick,
        // only when its line is inside the view.
        for (juce::int64 barIdx = ((firstBarIdx + labelStep - 1) / labelStep) * labelStep;
             barIdx <= lastBarIdx; barIdx += labelStep)
        {
            const juce::int64 t = (juce::int64) ((double) barIdx * barSamples);
            const float x = sampleToX(t);
            if (x >= 0.0f && x <= (float) contentWidth)
                ticks.labelled.push_back({ x, t });
        }

        // Secondary ticks: beat ticks (only while beats are wide enough) and
        // short ticks for unlabelled bars (only while bars are wide enough).
        // The beats of a partially visible bar at the left edge are still
        // included — they must not vanish with their bar's label.
        if (showBeats || (labelStep > 1 && showShortTicks))
        {
            for (juce::int64 barIdx = firstBarIdx; barIdx <= lastBarIdx; ++barIdx)
            {
                const juce::int64 t = (juce::int64) ((double) barIdx * barSamples);
                if (showBeats)
                {
                    for (int b = 1; b < (int) beatsPerBar; ++b)
                    {
                        const juce::int64 bt = t + (juce::int64) (b * beatSamples);
                        const float bx = sampleToX(bt);
                        if (bx > 0.0f && bx < (float) contentWidth)
                            ticks.beats.push_back({ bx, bt });
                    }
                }
                if (labelStep > 1 && barIdx % labelStep != 0)
                {
                    const float x = sampleToX(t);
                    if (x >= 0.0f && x <= (float) contentWidth)
                        ticks.unlabelled.push_back({ x, t });
                }
            }
        }
    }
    else
    {
        // Time ticks (mm:ss). Pick the smallest 1/2/5×10^k step whose
        // spacing stays >= ~80px at the current zoom, so the labels never
        // overlap when zoomed out.
        const double desiredSecs = 90.0 * samplesPerPixel / sampleRate;
        const double stepSecs[] = { 1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 900,
                                    1800, 3600, 7200, 14400, 21600, 43200, 86400 };
        double tickSecs = 86400.0; // fallback: the largest step (beyond any reachable zoom)
        for (double s : stepSecs)
        {
            if (s >= 0.9 * desiredSecs)
            {
                tickSecs = s;
                break;
            }
        }

        const double tickSamples = tickSecs * sampleRate;
        // Floor so the tick at the left edge of the view is included.
        const juce::int64 firstTick = (viewStart / (juce::int64) tickSamples) * (juce::int64) tickSamples;
        for (juce::int64 t = firstTick; t < rightEdgeSample; t += (juce::int64) tickSamples)
            ticks.labelled.push_back({ sampleToX(t), t });
    }
    return ticks;
}

void ArrangementView::drawRuler(juce::Graphics& g, juce::Rectangle<int> content,
                                const RulerTickPositions& ticks)
{
    // Ruler (prototype .ruler): panel background + 1px divider line at the bottom
    const auto r = juce::Rectangle<int>(0, 0, content.getWidth(), rulerHeight);
    g.setColour(MixotypeLookAndFeel::panelColour);
    g.fillRect(r);
    g.setColour(MixotypeLookAndFeel::dividerColour);
    g.fillRect(0, rulerHeight - 1, r.getWidth(), 1);

    const double sampleRate = engine.getEffectiveSampleRate();
    const double beatSamples = samplesPerBeat();
    const double barSamples = beatSamples
        * (4.0 * engine.getTimeSignatureNum() / juce::jmax(1, engine.getTimeSignatureDen()));

    if (timebase == Timebase::Bars)
    {
        // Bar numbers (mono 14px, secondary colour) above the main 12px
        // ticks (prototype .ruler-mark.bar). The number comes from the
        // tick's sample (bar index = sample / barSamples), carried by the
        // shared tick computation so the ruler and the grid stay in lockstep.
        g.setColour(MixotypeLookAndFeel::textSecondary);
        g.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontSm));
        for (const auto& t : ticks.labelled)
            g.drawText(juce::String((juce::int64) (t.sample / barSamples) + 1),
                       t.x + 3, 2, 40, 14, juce::Justification::centredLeft);

        // Main ticks (labelled bars) and short ticks (unlabelled bars) share
        // the tertiary colour; both sit at the ruler bottom.
        g.setColour(MixotypeLookAndFeel::textTertiary);
        for (const auto& t : ticks.labelled)
            g.fillRect(t.x, (float) (rulerHeight - 12), 1.0f, 12.0f);
        for (const auto& t : ticks.unlabelled)
            g.fillRect(t.x, (float) (rulerHeight - 6), 1.0f, 6.0f);

        // Beat ticks (prototype .ruler-mark.beat): subtle border colour
        g.setColour(MixotypeLookAndFeel::borderSubtle);
        for (const auto& t : ticks.beats)
            g.fillRect(t.x, (float) (rulerHeight - 6), 1.0f, 6.0f);
    }
    else
    {
        // Time ticks (mm:ss): a 6px tick + label per tick, same style as the
        // bars-mode main ticks.
        g.setColour(MixotypeLookAndFeel::textTertiary);
        for (const auto& t : ticks.labelled)
        {
            g.fillRect(t.x, (float) (rulerHeight - 6), 1.0f, 6.0f);

            const double seconds = t.sample / sampleRate;
            const int mins = (int) (seconds / 60.0);
            const int secs = (int) seconds % 60;
            g.setColour(MixotypeLookAndFeel::textSecondary);
            g.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontSm));
            g.drawText(juce::String::formatted("%d:%02d", mins, secs),
                       juce::Rectangle<float>(t.x + 3, 3, 60, 14), juce::Justification::centredLeft);
        }
    }

    // Loop region on the ruler (prototype .loop-region: 4px accent bar at the top + boundary lines)
    if (const auto loopX = loopRegionXRange())
    {
        const auto loopColour = loopRegionColour();
        g.setColour(loopColour.withAlpha(0.6f));
        g.fillRect(loopX->getStart(), 0.0f, juce::jmax(1.0f, loopX->getLength()), 4.0f);
        g.setColour(loopColour);
        g.drawLine(loopX->getStart(), 0, loopX->getStart(), (float) rulerHeight, 1.0f);
        g.drawLine(loopX->getEnd(), 0, loopX->getEnd(), (float) rulerHeight, 1.0f);
    }

    // Loop selection preview while dragging on the ruler
    if (dragMode == DragMode::LoopSelect && loopDrag != nullptr && loopDrag->moved)
    {
        const float x1 = (float) juce::jmin(loopDrag->startX, loopDrag->currentX);
        const float x2 = (float) juce::jmax(loopDrag->startX, loopDrag->currentX);
        g.setColour(MixotypeLookAndFeel::accentColour.withAlpha(0.35f));
        g.fillRect(x1, 0.0f, juce::jmax(1.0f, x2 - x1), (float) rulerHeight);
    }
}

void ArrangementView::drawGridInto(juce::Graphics& g, const RulerTickPositions& ticks,
                                   juce::Rectangle<int> areaRect)
{
    // Vertical grid lines at the ruler tick positions (UiDesign.md §8.1),
    // drawn under the clips so they read in the empty lane areas (and in the
    // trailing space below the last lane). Each bar's first line (the bar /
    // time tick) is the primary grid level: a step brighter than the beat
    // lines, so the bar grid reads at a glance without dominating the lanes.
    g.setColour(MixotypeLookAndFeel::borderColour);
    for (const auto& t : ticks.labelled)
        g.fillRect(t.x, (float) areaRect.getY(), 1.0f, (float) areaRect.getHeight());
    for (const auto& t : ticks.unlabelled)
        g.fillRect(t.x, (float) areaRect.getY(), 1.0f, (float) areaRect.getHeight());
    g.setColour(MixotypeLookAndFeel::borderSubtle);
    for (const auto& t : ticks.beats)
        g.fillRect(t.x, (float) areaRect.getY(), 1.0f, (float) areaRect.getHeight());
}

void ArrangementView::drawLane(juce::Graphics& g, int lane, Track& track, juce::Rectangle<int> content,
                               const RulerTickPositions& ticks)
{
    auto laneRect = laneRectFor(lane, content);

    // Lane background (prototype .lane): dark base + faint alternate-row
    // highlight (.lane-alternate rgba(255,255,255,0.015)); muted tracks are
    // dimmed as a whole. The track colour is carried by the clips.
    g.setColour(MixotypeLookAndFeel::backgroundColour);
    g.fillRect(laneRect);
    if (lane % 2 == 1)
    {
        g.setColour(juce::Colours::white.withAlpha(0.015f));
        g.fillRect(laneRect);
    }
    if (track.isMuted())
    {
        g.setColour(juce::Colours::black.withAlpha(0.3f));
        g.fillRect(laneRect);
    }

    // Vertical grid lines at the ruler tick positions (UiDesign.md §8.1),
    // under the clips so they read in the empty lane areas. Drawn after the
    // mute dim so the timeline reference stays readable on muted tracks.
    drawGridInto(g, ticks, laneRect);

    // Clips (read from the live list without copying it)
    track.forEachClip([&](int i, const Clip& clip)
    {
        const auto xRange = clipXRange(clip);
        if (xRange.getEnd() < 0 || xRange.getStart() > content.getWidth())
            return;
        drawClip(g, track, clip, i, lane, content);
    });

    // Automation edit mode needs no lane-level dimming: when a parameter is
    // selected for the track the clips are drawn ghosted (no fill, grey
    // border and waveform — see drawClip), so the lane background and grid
    // lines show through and the envelope in the track colour stays the
    // visual focus.

    // Bottom divider line (prototype .lane border-bottom --divider)
    g.setColour(MixotypeLookAndFeel::dividerColour);
    g.fillRect(0, laneRect.getBottom() - 1, laneRect.getWidth(), 1);

    // Automation envelope
    drawAutomation(g, track, lane, content);
}

namespace
{
    // Fade curve shape: maps t∈[0,1] to the fade gain — linear /
    // logarithmic (fast start) / exponential (slow start) / cosine
    // (equal-power). The same shapes the engine's render ramp applies
    // (Track.cpp), shared by the shading hypotenuse and the waveform
    // amplitude scale below.
    float clipFadeShape(float t, int curve)
    {
        switch (curve)
        {
            case 1:  return t * t; // log: rises fast, tails off
            case 2:  return t * (2.0f - t); // exp: rises slowly
            case 3:  return 0.5f - 0.5f * std::cos(juce::MathConstants<float>::pi * t);
            default: return t; // linear
        }
    }

    // Fade gain at a clip-relative position (0..clip.length): 1 outside the
    // fade regions, the curve shape inside — so the waveform amplitude
    // shrinks toward the clip edges exactly like the audible fade.
    float clipFadeGainAt(const Clip& clip, juce::int64 clipPos)
    {
        clipPos = juce::jlimit<juce::int64>(0, clip.length, clipPos);
        if (clip.fadeInSamples > 0 && clipPos < clip.fadeInSamples)
            return clipFadeShape((float) clipPos / (float) clip.fadeInSamples, clip.fadeCurve);
        const juce::int64 fadeOutStart = clip.length - clip.fadeOutSamples;
        if (clip.fadeOutSamples > 0 && clipPos >= fadeOutStart)
            return clipFadeShape((float) (clip.length - clipPos) / (float) clip.fadeOutSamples,
                                 clip.fadeCurve);
        return 1.0f;
    }

    // Display gain at a clip-relative position: the fade curve × the gain
    // envelope (only while gain adjustment is enabled) — the waveform
    // amplitude follows exactly what the engine applies, so a dipped curve
    // visibly shrinks the waveform under it (UiDesign.md §8.1).
    float clipDisplayGainAt(const Clip& clip, juce::int64 clipPos)
    {
        const float fadeGain = clipFadeGainAt(clip, clipPos);
        if (!clip.gainEnvelopeEnabled || fadeGain <= 0.0f)
            return fadeGain;
        return fadeGain * clipEnvelopeGainAt(clip.gainEnvelope, clipPos);
    }

    // The fade shading: a triangle from the clip edge to the fade end,
    // anchored at the clip's TOP edge — gain reads bottom (silence) to top
    // (full), so the curve end that follows the drag sits at the top corner
    // where the handle is. The hypotenuse follows the clip's fade curve, so
    // the shaded area reads as the audible ramp.
    void drawFadeTriangle(juce::Graphics& g, juce::Rectangle<float> clipRect, float fadeX,
                          bool fromLeft, int curve)
    {
        const float x0 = fromLeft ? clipRect.getX() : fadeX;
        const float x1 = fromLeft ? fadeX : clipRect.getRight();
        const float h = clipRect.getHeight();

        juce::Path p;
        p.startNewSubPath(x0, clipRect.getY());
        p.lineTo(x1, clipRect.getY());
        constexpr int steps = 12;
        for (int i = steps; i >= 0; --i)
        {
            const float t = (float) i / (float) steps;
            const float g = fromLeft ? clipFadeShape(t, curve) : clipFadeShape(1.0f - t, curve);
            p.lineTo(x0 + (x1 - x0) * t, clipRect.getY() + (1.0f - g) * h);
        }
        p.closeSubPath();
        g.setColour(juce::Colours::black.withAlpha(0.4f));
        g.fillPath(p);
    }
}

void ArrangementView::drawClip(juce::Graphics& g, Track& track, const Clip& clip, int clipIndex,
                               int lane, juce::Rectangle<int> content)
{
    const auto laneRect = laneRectFor(lane, content);
    const auto& colors = track.getColors();

    // Clip (prototype .clip): 4px inset top and bottom, 2px rounded corners,
    // 1px semi-transparent white border; theme-coloured border when selected.
    // The fill is translucent so the vertical grid lines behind the clip stay
    // readable (UiDesign.md §8.1); the opaque waveform lines above still
    // carry the audio content.
    const auto xRange = clipXRange(clip);
    auto clipRect = juce::Rectangle<float>(xRange.getStart(), (float) laneRect.getY() + clipInset,
                                           juce::jmax(1.0f, xRange.getLength()),
                                           (float) laneRect.getHeight() - 2 * clipInset);

    const bool isSelected = isClipSelected(track.getId(), clipIndex);
    // Automation edit mode (a parameter is selected for this track): clips
    // are locked and drawn ghosted — a very dim semi-transparent grey fill
    // (so the lane background and grid lines keep showing through), with the
    // border and waveform in a bright grey (UiDesign.md §8.1). Selection is
    // impossible in this mode (ArrangementViewEditing), so the accent
    // selection border is skipped too.
    const bool automationGhost = !track.getSelectedAutomationParam().isEmpty();
    // A muted clip dims like a muted track: weaker fill and waveform (the
    // lane-level mute dim only covers the track mute, UiDesign.md §8.1).
    const bool clipMuted = clip.muted;
    g.setColour(automationGhost ? MixotypeLookAndFeel::surfaceColour.withAlpha(0.6f)
                                : colors.waveform.withAlpha(clipMuted ? 0.35f : 0.75f));
    g.fillRoundedRectangle(clipRect, MixotypeLookAndFeel::radiusSm);
    g.setColour(automationGhost ? MixotypeLookAndFeel::textSecondary
               : (isSelected ? MixotypeLookAndFeel::accentColour
                             : juce::Colours::white.withAlpha(0.08f)));
    g.drawRoundedRectangle(clipRect, MixotypeLookAndFeel::radiusSm,
                           (automationGhost || !isSelected) ? 1.0f : 2.0f);

    if (clip.samples != nullptr && clipRect.getWidth() > 2.0f)
    {
        const auto waveformColour = automationGhost ? MixotypeLookAndFeel::textSecondary
            : colors.waveformLine.withAlpha(clipMuted ? 0.35f : 1.0f);
        // The clip always shows its ORIGINAL audio (UiDesign.md §8.1): a
        // stereo clip splits the clip area into an upper L and a lower R
        // half, each drawing its channel's waveform from the per-channel peak
        // pyramid; a mono clip draws one aggregated waveform. The display
        // follows the clip's own channel count, NOT the track's working mode
        // - switching the mode only changes the playback conversion, never
        // what the clip shows.
        if (clip.samples->getNumChannels() >= 2)
        {
            const float halfH = clipRect.getHeight() * 0.5f;
            const auto topHalf = clipRect.withHeight(halfH);
            const auto bottomHalf = clipRect.withTop(clipRect.getY() + halfH)
                                           .withHeight(clipRect.getHeight() - halfH);
            drawWaveformInto(g, clip, topHalf, waveformColour, 0);
            drawWaveformInto(g, clip, bottomHalf, waveformColour, 1);
        }
        else
        {
            drawWaveformInto(g, clip, clipRect, waveformColour);
        }
    }

    // Skeleton clip awaiting its background import: a rotating arc spinner
    // at the clip's centre (the view repaints at 30 Hz, so it animates).
    if (clip.loading && clipRect.getWidth() > 12.0f)
    {
        const juce::int64 ms = juce::Time::getMillisecondCounter();
        const float angle = juce::degreesToRadians((float) ((ms / 6) % 360));
        const float radius = juce::jmin(9.0f, clipRect.getHeight() * 0.18f);
        const auto centre = clipRect.getCentre();
        juce::Path arc;
        arc.addArc(centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f,
                   angle, angle + juce::degreesToRadians(250.0f), true);
        g.setColour(juce::Colours::white.withAlpha(0.85f));
        g.strokePath(arc, juce::PathStrokeType(2.0f));
    }

    // Fade curves (skipped in ghost mode: the dark shading would dim the
    // lane and grid the clip is meant to let through)
    if (!automationGhost)
    {
        if (clip.fadeInSamples > 0 && clipRect.getWidth() > 4.0f)
            drawFadeTriangle(g, clipRect, sampleToX(clip.startTime + clip.fadeInSamples),
                             true, clip.fadeCurve);
        if (clip.fadeOutSamples > 0 && clipRect.getWidth() > 4.0f)
            drawFadeTriangle(g, clipRect, sampleToX(clip.startTime + clip.length - clip.fadeOutSamples),
                             false, clip.fadeCurve);

        // Fade-handle grab triangles: drag the handle to create or adjust a
        // fade (the hit zone follows it, fadeHandleHitSize). Each handle
        // sits at the TOP end of its fade curve — the fade end for the
        // fade-in, the fade start for the fade-out — so it slides along the
        // clip's top edge with the fade length, landing on the clip's corner
        // when the fade is zero. A small right triangle with its right angle
        // at the curve's top end, pointing into the clip. Highlighted while
        // hovered.
        const bool handleHovered = fadeHoverTrack == track.getId()
                                   && fadeHoverClip == clipIndex;
        if (clipRect.getWidth() > fadeHandleHitSize * 2.0f)
        {
            const float fadeInX = sampleToX(clip.startTime + clip.fadeInSamples);
            const float fadeOutX = sampleToX(clip.startTime + clip.length - clip.fadeOutSamples);
            const auto drawFadeHandle = [&](bool left)
            {
                // Drawn smaller than the grab zone (fadeHandleDrawSize vs
                // fadeHandleHitSize): an invisible margin keeps the handle
                // easy to grab without a bulky visual.
                const float s = fadeHandleDrawSize;
                const float anchorX = left ? fadeInX : fadeOutX;
                juce::Path p;
                if (left)
                {
                    p.startNewSubPath(anchorX, clipRect.getY());
                    p.lineTo(anchorX + s, clipRect.getY());
                    p.lineTo(anchorX, clipRect.getY() + s);
                }
                else
                {
                    p.startNewSubPath(anchorX - s, clipRect.getY());
                    p.lineTo(anchorX, clipRect.getY());
                    p.lineTo(anchorX, clipRect.getY() + s);
                }
                p.closeSubPath();
                const bool hovered = handleHovered
                                     && (left ? fadeHoverIn : !fadeHoverIn);
                g.setColour(hovered ? MixotypeLookAndFeel::accentColour
                                    : juce::Colours::white.withAlpha(0.45f));
                g.fillPath(p);
            };
            drawFadeHandle(true);
            drawFadeHandle(false);
        }
    }

    // Gain envelope: an editable polyline inside the clip (accent colour,
    // readable against the waveform). Gain maps linearly to the clip
    // height: 0 = bottom, 2 = top, 1 = middle. Drawn only while gain
    // adjustment is enabled — disabling hides the curve (its points stay
    // inert on the clip). Points are draggable (ArrangementViewEditing),
    // double-click near the line adds one, right-click on a point types its
    // value, Delete/Backspace removes the hovered point.
    if (clip.gainEnvelopeEnabled && !clip.gainEnvelope.empty() && !automationGhost)
    {
        juce::Path envPath;
        for (size_t i = 0; i < clip.gainEnvelope.size(); ++i)
        {
            const auto& pt = clip.gainEnvelope[i];
            const float x = sampleToX(clip.startTime + pt.time);
            const float y = clipRect.getBottom() - clipRect.getHeight() * (pt.gain / 2.0f);
            if (i == 0)
                envPath.startNewSubPath(x, y);
            else
                envPath.lineTo(x, y);
        }
        g.setColour(MixotypeLookAndFeel::accentColour.withAlpha(0.9f));
        g.strokePath(envPath, juce::PathStrokeType(1.5f));

        // Points (mirroring the automation points, UiDesign.md §8.1): 6px
        // accent circles, 8px + brightened on hover (the delete-key target).
        for (size_t i = 0; i < clip.gainEnvelope.size(); ++i)
        {
            const auto& pt = clip.gainEnvelope[i];
            const float x = sampleToX(clip.startTime + pt.time);
            const float y = clipRect.getBottom() - clipRect.getHeight() * (pt.gain / 2.0f);
            const bool isHovered = envelopeHover != nullptr
                                   && envelopeHover->trackId == track.getId()
                                   && envelopeHover->clipIndex == clipIndex
                                   && envelopeHover->pointIndex == (int) i;
            const float size = isHovered ? 8.0f : 6.0f;
            g.setColour(isHovered ? MixotypeLookAndFeel::accentColour.brighter(0.08f)
                                  : MixotypeLookAndFeel::accentColour);
            g.fillEllipse(x - size * 0.5f, y - size * 0.5f, size, size);
        }

        // Drag readout: while a point is being dragged, a small floating
        // box next to it shows the gain in the mixer fader dB format (the
        // same tooltip style as the automation drag tip, UiDesign.md §8.1).
        if (envelopeDrag != nullptr && envelopeDrag->trackId == track.getId()
            && envelopeDrag->clipIndex == clipIndex)
        {
            const float px = sampleToX(clip.startTime + envelopeDrag->time);
            const float py = clipRect.getBottom()
                             - clipRect.getHeight() * (envelopeDrag->gain / 2.0f);
            const auto text = UiHelpers::formatFaderValue(envelopeDrag->gain);
            const auto font = MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontXs);
            auto tip = juce::Rectangle<float>(px + 10.0f, py - 22.0f,
                                              juce::GlyphArrangement::getStringWidth(font, text)
                                                  + 14.0f,
                                              18.0f);
            tip = tip.getIntersection(juce::Rectangle<float>(content.getX(), content.getY(),
                                                             content.getWidth(),
                                                             content.getHeight()));
            g.setColour(MixotypeLookAndFeel::elevatedColour);
            g.fillRoundedRectangle(tip, MixotypeLookAndFeel::radiusSm);
            g.setColour(MixotypeLookAndFeel::borderColour);
            g.drawRoundedRectangle(tip, MixotypeLookAndFeel::radiusSm, 1.0f);
            g.setColour(MixotypeLookAndFeel::textSecondary);
            g.setFont(font);
            g.drawText(text, tip, juce::Justification::centred);
        }
    }

    // Clip label (grey in ghost mode — the black text needs the coloured
    // fill behind it to read)
    g.setColour(automationGhost ? MixotypeLookAndFeel::textSecondary
                                : juce::Colours::black.withAlpha(0.6f));
    g.setFont(juce::Font(MixotypeLookAndFeel::smallFontSize));
    g.drawText(juce::File(clip.filePath).getFileName(),
               clipRect.removeFromTop(16), juce::Justification::centred);
}

void ArrangementView::drawWaveformInto(juce::Graphics& g, const Clip& clip,
                                       juce::Rectangle<float> clipRect, juce::Colour colour,
                                       int channel)
{
    // Prefer the cached peak pyramid (each pixel column reads 1-16 min/max
    // blocks instead of rescanning the raw samples); it reports false when
    // the zoom is finer than its smallest block, in which case the raw scan
    // below is used (at that zoom it is bounded by a few dozen reads per
    // column, and it is the only option when no cache exists).
    if (clip.peaks != nullptr
        && drawWaveformFromPeaks(g, *clip.peaks, clip, clipRect, colour, channel))
        return;

    drawWaveformFromSamples(g, clip, clipRect, colour, channel);
}

bool ArrangementView::drawWaveformFromPeaks(juce::Graphics& g, const ClipPeaks& peaks,
                                            const Clip& clip, juce::Rectangle<float> clipRect,
                                            juce::Colour colour, int channel)
{
    const int level = peaks.levelForZoom(samplesPerPixel);
    if (level < 0)
        return false;

    const int startCol = juce::jmax(0, (int) std::floor(clipRect.getX()));
    const int endCol = juce::jmin(getWidth(), (int) std::ceil(clipRect.getRight()));
    if (endCol <= startCol)
        return true;

    const auto& mins = peaks.minValues[level];
    const auto& maxs = peaks.maxValues[level];
    if (mins.empty())
        return true;

    const juce::int64 blockSize = peaks.blockSize(level);
    const juce::int64 numBlocks = peaks.blockCount(level);
    // Per-channel data: the channel-major offset (channelOffset clamps a
    // missing channel — e.g. a mono clip on a stereo track draws the same
    // waveform in both halves). Aggregate mode (-1) merges every channel,
    // matching the raw scan's aggregation.
    const bool aggregate = channel < 0;
    const juce::int64 chOffset = aggregate ? 0 : peaks.channelOffset(level, channel);
    const int numChannels = peaks.channelCount;

    const float centreY = clipRect.getY() + clipRect.getHeight() * 0.5f;
    // The right strip "Height" slider scales the waveform on the vertical
    // axis (1.0 = original size, UiDesign.md §6.5); the line is clamped to
    // the clip bounds so the zoom cannot spill out of the clip rectangle.
    // Stereo halves draw in a tighter inset (4px) so each channel fills its
    // half; the full-height mono waveform keeps the 6px inset.
    const float inset = aggregate ? 6.0f : 4.0f;
    const float halfH = (clipRect.getHeight() * 0.5f - inset) * (float) waveformZoom;

    // Waveform line: the track's saturated base colour (UiDesign.md §8.1)
    g.setColour(colour);

    for (int col = startCol; col < endCol; ++col)
    {
        // Clip-relative position + the content-window offset (sourceOffset):
        // split halves and left-trimmed clips draw the source from their
        // window start, the same mapping the audio thread plays.
        const juce::int64 clipPos = xToSample((float) col) - clip.startTime + clip.sourceOffset;
        const juce::int64 clipPosEnd = clipPos + (juce::int64) samplesPerPixel;
        if (clipPosEnd <= 0 || clipPos >= clip.length)
            continue;

        // Reversed clips mirror the source: clip offset 0 shows the source's
        // LAST sample, so the peak lookup runs backwards through the source.
        // A column entirely past the source start (the clip's extended tail)
        // is silence and skipped like the forward path.
        const juce::int64 srcLen = clip.samples->getNumSamples();
        juce::int64 sampleStart = clipPos;
        if (clip.reversed)
        {
            if (clipPos >= srcLen)
                continue;
            sampleStart = srcLen - 1 - clipPos;
        }
        const juce::int64 sampleEnd = sampleStart + (juce::int64) samplesPerPixel;

        // Aggregate the min/max of every block the column touches. Blocks
        // past the source's end hold silence and simply leave the
        // accumulator untouched.
        const juce::int64 b0 = juce::jmax<juce::int64>(0, sampleStart / blockSize);
        const juce::int64 b1 = juce::jmin(numBlocks, (sampleEnd - 1) / blockSize + 1);
        if (b1 <= b0)
            continue;

        float minVal = 1.0f, maxVal = -1.0f;
        if (aggregate)
        {
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const juce::int64 base = ch * numBlocks;
                for (juce::int64 b = b0; b < b1; ++b)
                {
                    minVal = juce::jmin(minVal, mins[(size_t) (base + b)]);
                    maxVal = juce::jmax(maxVal, maxs[(size_t) (base + b)]);
                }
            }
        }
        else
        {
            for (juce::int64 b = b0; b < b1; ++b)
            {
                minVal = juce::jmin(minVal, mins[(size_t) (chOffset + b)]);
                maxVal = juce::jmax(maxVal, maxs[(size_t) (chOffset + b)]);
            }
        }
        if (maxVal < minVal)
            continue;

        // Fades scale the displayed amplitude (UiDesign.md §8.1): the
        // waveform shrinks toward the clip edges along the fade curve, like
        // the audible ramp (clipPos - sourceOffset = position within the
        // clip's timeline, the same space the engine ramps in). The gain
        // envelope (when enabled) scales it the same way, so the waveform
        // mirrors the applied gain shape.
        const float ampGain = clipDisplayGainAt(clip, clipPos - clip.sourceOffset);
        if (ampGain <= 0.0f)
            continue;

        const float y1 = juce::jmax(clipRect.getY(), centreY - maxVal * ampGain * halfH);
        const float y2 = juce::jmin(clipRect.getBottom(), centreY - minVal * ampGain * halfH);
        g.drawLine((float) col + 0.5f, y1, (float) col + 0.5f, y2, 1.0f);
    }
    return true;
}

void ArrangementView::drawWaveformFromSamples(juce::Graphics& g, const Clip& clip,
                                              juce::Rectangle<float> clipRect, juce::Colour colour,
                                              int channel)
{
    const auto& samples = *clip.samples;
    const int numChannels = samples.getNumChannels();
    if (numChannels == 0)
        return;

    // The source channel to draw: -1 aggregates every channel (mono view),
    // otherwise a specific channel (a missing one clamps - a mono clip on a
    // stereo track draws its only channel in both halves).
    const int srcCh = channel < 0 ? -1 : juce::jmin(channel, numChannels - 1);

    // Map the visible pixel columns to sample ranges within the clip
    const int startCol = juce::jmax(0, (int) std::floor(clipRect.getX()));
    const int endCol = juce::jmin(getWidth(), (int) std::ceil(clipRect.getRight()));
    if (endCol <= startCol)
        return;

    // Sub-sample when zoomed out so drawing stays bounded
    const int subsampleStep = juce::jmax(1, (int) (samplesPerPixel / 32.0));

    const float centreY = clipRect.getY() + clipRect.getHeight() * 0.5f;
    // The right strip "Height" slider scales the waveform on the vertical
    // axis (1.0 = original size, UiDesign.md §6.5); the line is clamped to
    // the clip bounds so the zoom cannot spill out of the clip rectangle.
    // Same per-view inset as the peak path (6px mono, 4px per split half).
    const float inset = srcCh < 0 ? 6.0f : 4.0f;
    const float halfH = (clipRect.getHeight() * 0.5f - inset) * (float) waveformZoom;

    // Waveform line: the track's saturated base colour (UiDesign.md §8.1)
    g.setColour(colour);

    for (int col = startCol; col < endCol; ++col)
    {
        // Clip-relative position + the content-window offset (sourceOffset):
        // split halves and left-trimmed clips draw the source from their
        // window start, the same mapping the audio thread plays.
        const juce::int64 clipPos = xToSample((float) col) - clip.startTime + clip.sourceOffset;
        const juce::int64 clipPosEnd = clipPos + (juce::int64) samplesPerPixel;
        if (clipPosEnd <= 0 || clipPos >= clip.length)
            continue;

        // Reversed clips mirror the source (same mapping as the peak path);
        // a column entirely past the source start is silence.
        const int srcLen = samples.getNumSamples();
        juce::int64 sampleStart = clipPos;
        if (clip.reversed)
        {
            if (clipPos >= srcLen)
                continue;
            sampleStart = srcLen - 1 - clipPos;
        }
        const juce::int64 sampleEnd = sampleStart + (juce::int64) samplesPerPixel;

        const int s0 = juce::jmax(0, (int) sampleStart);
        const int s1 = juce::jmin(srcLen, (int) sampleEnd);

        float minVal = 1.0f, maxVal = -1.0f;
        for (int s = s0; s < s1; s += subsampleStep)
        {
            if (srcCh < 0)
            {
                for (int ch = 0; ch < numChannels; ++ch)
                {
                    const float v = samples.getSample(ch, s);
                    minVal = juce::jmin(minVal, v);
                    maxVal = juce::jmax(maxVal, v);
                }
            }
            else
            {
                const float v = samples.getSample(srcCh, s);
                minVal = juce::jmin(minVal, v);
                maxVal = juce::jmax(maxVal, v);
            }
        }

        if (maxVal < minVal)
            continue;

        // Same fade amplitude scale as the peak path (see above).
        const float ampGain = clipDisplayGainAt(clip, clipPos - clip.sourceOffset);
        if (ampGain <= 0.0f)
            continue;

        const float y1 = juce::jmax(clipRect.getY(), centreY - maxVal * ampGain * halfH);
        const float y2 = juce::jmin(clipRect.getBottom(), centreY - minVal * ampGain * halfH);
        g.drawLine((float) col + 0.5f, y1, (float) col + 0.5f, y2, 1.0f);
    }
}

void ArrangementView::drawAutomation(juce::Graphics& g, Track& track, int lane,
                                     juce::Rectangle<int> content)
{
    // The curve to display comes from the track's automation dropdown
    // (track list); an empty selection means no curve. The envelope is
    // painted in the track colour (the saturation-boosted waveform variant
    // `automationLine`, UiDesign.md §8.1/§8.6) instead of the global accent,
    // so each curve reads as belonging to its track — and stands out against
    // the ghosted grey clips.
    const auto& colors = track.getColors();
    auto points = selectedCurvePoints(track);
    if (points.empty())
    {
        // No points yet (or no curve selected): when a parameter IS selected,
        // draw a dashed neutral baseline so the envelope lane is visible
        // before the first point is added (double-click the lane to add one).
        // The baseline sits at the parameter's CURRENT value (fader / pan /
        // plugin knob / send level), so the curve starts from the existing
        // setting and the first double-click point lands on it (UiDesign.md §8.1).
        const auto paramId = track.getSelectedAutomationParam();
        if (paramId.isEmpty())
            return;
        const float y = yForValue(lane, automationParamCurrentValue(track, paramId), paramId);
        g.setColour(colors.automationLine.withAlpha(0.35f));
        const float dashLengths[] = { 4.0f, 4.0f };
        g.drawDashedLine(juce::Line<float>(0.0f, y, (float) content.getWidth(), y),
                         dashLengths, 2, 4.0f, 1.0f);
        return;
    }

    // Apply the drag preview: replace the dragged point's time AND value so
    // the envelope follows the mouse live (not just on release). Re-sort so
    // the interpolation scan below sees ascending times.
    const auto paramId = track.getSelectedAutomationParam();
    if (automationDrag != nullptr && automationDrag->trackId == track.getId()
        && automationDrag->paramId == paramId
        && automationDrag->pointIndex >= 0 && automationDrag->pointIndex < (int) points.size())
    {
        points[automationDrag->pointIndex].time = automationDrag->time;
        points[automationDrag->pointIndex].value = automationDrag->value;
        std::sort(points.begin(), points.end(),
                  [](const AutomationPoint& a, const AutomationPoint& b)
                  { return a.time < b.time; });
    }

    // Envelope line (prototype .automation-envelope: track colour, 1.5px, 0.8
    // opacity): a polyline through the control points. The y-axis mapping is
    // already parameter-specific (dB for volume, linear for the rest), so
    // straight screen segments are exactly the interpolation the engine
    // applies — sampling a value-space interpolation through the nonlinear
    // volume mapping would bow the segments into curves. Outside the first
    // and last point the line stays flat (interpolation clamps there). The
    // vertices come from envelopeVertices, shared with the double-click hit
    // test, so the insertable zone is exactly the painted line.
    const float viewWidth = (float) content.getWidth();
    juce::Path line;
    const auto vertices = envelopeVertices(lane, points, paramId, viewWidth);
    if (!vertices.empty())
    {
        line.startNewSubPath(vertices.front());
        for (int i = 1; i < (int) vertices.size(); ++i)
            line.lineTo(vertices[i]);
    }

    g.setColour(colors.automationLine.withAlpha(0.8f));
    g.strokePath(line, juce::PathStrokeType(1.5f));

    // Points (prototype .automation-point): 6px circle, track-colour fill +
    // 1px primary outline; 1.3x scale-up and brightening on hover
    for (int i = 0; i < (int) points.size(); ++i)
    {
        const auto& pt = points[i];
        const float x = sampleToX((juce::int64) pt.time);
        if (x < -20 || x > content.getWidth() + 20)
            continue;
        const float y = yForValue(lane, pt.value, paramId);

        const bool isHovered = hover != nullptr && hover->trackId == track.getId()
                               && hover->paramId == paramId && hover->pointIndex == i;
        const float size = isHovered ? 8.0f : 6.0f;
        const auto pointRect = juce::Rectangle<float>(x - size * 0.5f, y - size * 0.5f, size, size);
        g.setColour(isHovered ? colors.automationLine.brighter(0.08f)
                              : colors.automationLine);
        g.fillEllipse(pointRect);
        g.setColour(MixotypeLookAndFeel::textColour);
        g.drawEllipse(pointRect, 1.0f);
    }

    // Drag readout: while a point is being dragged, a small floating box
    // next to it shows the parameter's value in the mixer readout format
    // (UiDesign.md §8.2; tooltip style: elevated background + default
    // border, §8.5). Drawn last so it sits above the envelope.
    if (automationDrag != nullptr && automationDrag->trackId == track.getId()
        && automationDrag->paramId == paramId)
    {
        const float px = sampleToX((juce::int64) automationDrag->time);
        const float py = yForValue(lane, automationDrag->value, paramId);
        const auto text = UiHelpers::formatAutomationValue(paramId, automationDrag->value);
        const auto font = MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontXs);
        auto tip = juce::Rectangle<float>(px + 10.0f, py - 22.0f,
                                          juce::GlyphArrangement::getStringWidth(font, text) + 14.0f,
                                          18.0f);
        tip = tip.getIntersection(juce::Rectangle<float>(content.getX(), content.getY(),
                                                         content.getWidth(), content.getHeight()));
        g.setColour(MixotypeLookAndFeel::elevatedColour);
        g.fillRoundedRectangle(tip, MixotypeLookAndFeel::radiusSm);
        g.setColour(MixotypeLookAndFeel::borderColour);
        g.drawRoundedRectangle(tip, MixotypeLookAndFeel::radiusSm, 1.0f);
        g.setColour(MixotypeLookAndFeel::textSecondary);
        g.setFont(font);
        g.drawText(text, tip, juce::Justification::centred);
    }
}

std::vector<juce::Point<float>> ArrangementView::envelopeVertices(
    int lane, const std::vector<AutomationPoint>& points,
    const juce::String& paramId, float viewWidth) const
{
    // The painted envelope polyline, exactly as drawAutomation strokes it:
    // flat lead-in from the viewport edge to the first point (when it is on
    // screen), the point-to-point segments clipped to the viewport, and a
    // flat tail-out from the last point to the viewport edge. Y is the
    // parameter-specific mapping (dB for volume), so the vertices ARE the
    // engine's interpolation sampled at the point times.
    std::vector<juce::Point<float>> vertices;
    if (points.empty())
        return vertices;

    const float xFirst = sampleToX((juce::int64) points.front().time);
    const float yFirst = yForValue(lane, points.front().value, paramId);
    if (xFirst > 0.0f)
        vertices.emplace_back(0.0f, yFirst);

    for (int i = 0; i + 1 < (int) points.size(); ++i)
    {
        float x0 = sampleToX((juce::int64) points[i].time);
        float y0 = yForValue(lane, points[i].value, paramId);
        float x1 = sampleToX((juce::int64) points[i + 1].time);
        float y1 = yForValue(lane, points[i + 1].value, paramId);

        if (x1 <= x0)        continue; // degenerate (duplicate-time) pair
        if (x1 <= 0.0f)      continue; // segment entirely left of the viewport
        if (x0 >= viewWidth) break;    // the rest lies right of the viewport

        // Clip to the viewport, sliding y along the segment.
        if (x0 < 0.0f)
        {
            y0 += (0.0f - x0) / (x1 - x0) * (y1 - y0);
            x0 = 0.0f;
        }
        if (x1 > viewWidth)
        {
            y1 = y0 + (viewWidth - x0) / (x1 - x0) * (y1 - y0);
            x1 = viewWidth;
        }
        vertices.emplace_back(x0, y0);
        vertices.emplace_back(x1, y1);
    }

    // Flat tail-out from the last point to the viewport edge.
    const float xLast = sampleToX((juce::int64) points.back().time);
    const float yLast = yForValue(lane, points.back().value, paramId);
    if (xLast < viewWidth)
    {
        vertices.emplace_back(juce::jmax(0.0f, xLast), yLast);
        vertices.emplace_back(viewWidth, yLast);
    }
    return vertices;
}

void ArrangementView::drawLoopRegion(juce::Graphics& g, juce::Rectangle<int> content)
{
    const auto loopX = loopRegionXRange();
    if (!loopX.has_value())
        return;
    const float x1 = loopX->getStart();
    const float x2 = loopX->getEnd();
    if (x2 < 0 || x1 > content.getWidth())
        return;

    const auto lanesRect = juce::Rectangle<int>((int) juce::jmax(0.0f, x1), rulerHeight,
                                                (int) juce::jmax(1.0f, x2 - x1),
                                                content.getHeight() - rulerHeight);
    const auto loopColour = loopRegionColour();
    g.setColour(loopColour.withAlpha(0.06f));
    g.fillRect(lanesRect);
    g.setColour(loopColour.withAlpha(0.5f));
    g.drawLine(x1, (float) rulerHeight, x1, (float) content.getHeight(), 1.0f);
    g.drawLine(x2, (float) rulerHeight, x2, (float) content.getHeight(), 1.0f);
}

std::optional<juce::Range<float>> ArrangementView::loopRegionXRange() const
{
    if (engine.getLoopEnd() <= engine.getLoopStart())
        return std::nullopt;
    return juce::Range<float>(sampleToX(engine.getLoopStart()), sampleToX(engine.getLoopEnd()));
}

void ArrangementView::drawMarquee(juce::Graphics& g, juce::Rectangle<int> content)
{
    if (marquee == nullptr || !marquee->moved)
        return;

    // Content-space box (samples x lanes) to screen pixels.
    const float x1 = sampleToX(juce::jmin(marquee->startSample, marquee->currentSample));
    const float x2 = sampleToX(juce::jmax(marquee->startSample, marquee->currentSample));
    const float y1 = laneTopY(marquee->startLane);
    const float y2 = laneTopY(marquee->currentLane)
                     + (float) laneHeightAt(marquee->currentLane);
    const float top = juce::jmin(y1, y2);
    const float bottom = juce::jmax(y1, y2);
    const auto box = juce::Rectangle<float>(x1, top, x2 - x1, bottom - top);

    g.setColour(MixotypeLookAndFeel::accentColour.withAlpha(0.08f));
    g.fillRect(box);
    g.setColour(MixotypeLookAndFeel::accentColour.withAlpha(0.7f));
    g.drawRect(box, 1.0f);
}

juce::Colour ArrangementView::loopRegionColour() const
{
    return engine.isLoopEnabled() ? MixotypeLookAndFeel::accentColour
                                  : MixotypeLookAndFeel::textTertiary;
}

std::vector<AutomationPoint> ArrangementView::selectedCurvePoints(Track& track) const
{
    const auto paramId = track.getSelectedAutomationParam();
    if (paramId.isEmpty())
        return {};
    return engine.getAutomation().getCurvePoints(track.getId(), paramId);
}
