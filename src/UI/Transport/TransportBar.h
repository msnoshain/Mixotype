#pragma once
#include <JuceHeader.h>
#include "../../Audio/Engine.h"
#include "../../App/ProjectManager.h"
#include <functional>

// Transport controls: play/stop/pause, loop toggle, BPM and a playback
// position display (single row, horizontally centred). Double-clicking the
// position jumps to an entered time (mm:ss.mmm or plain seconds).
// Time signature / snap / follow moved to TimelineSettingsBar (2026-08).
class TransportBar : public juce::Component,
                     public juce::Timer
{
public:
    // Transport button (prototype .transport-btn): a purely graphical square button,
    // with a self-drawn Path icon scaled to 50% of the button height and centred
    // (design language §7.1 icons)
    class TransportButton : public juce::TextButton
    {
    public:
        enum class Icon { Play, Pause, Stop, Loop };

        TransportButton(const juce::String& label, Icon iconType)
            : juce::TextButton(label), iconType(iconType)
        {
        }

        void paintButton(juce::Graphics& g, bool highlighted, bool down) override;

    private:
        Icon iconType;
        static juce::Path makeIcon(Icon type);
    };

    // BPM numeric input: the former IncDecButtons slider merged into a single
    // self-drawn control - one compact framed box (surface background + border)
    // with a bare text editor inside and a narrow arrow column (14px) on the right
    // holding two small chevrons; fixes the 58px text box that truncated the 18px
    // monospace digits with an ellipsis (see UI_DESIGN.md §10 difference record #17)
    class BpmSpinBox : public juce::Component
    {
    public:
        static constexpr int textWidth = 64;   // "120.0" in 18px mono ≈54px + edit margin
        static constexpr int arrowWidth = 14;  // up/down arrow column (narrow, shares the box with the text area)
        static constexpr int preferredHeight = 28; // compact control height (vertically centred)

        BpmSpinBox(Engine& engine, ProjectManager& projectManager);

        void paint(juce::Graphics& g) override;
        void resized() override;
        void mouseMove(const juce::MouseEvent& e) override;
        void mouseExit(const juce::MouseEvent&) override;
        void mouseDown(const juce::MouseEvent& e) override;

        void setValue(double bpm, juce::NotificationType notify); // timer sync (skipped while editing)
        double getValue() const { return textEditor.getText().getDoubleValue(); }

    private:
        Engine& engine;
        ProjectManager& projectManager;
        juce::TextEditor textEditor;
        bool hoverUp = false, hoverDown = false;

        void commitText();       // Enter: parse input and write back to the engine (invalid input reverts to the current value)
        void stepBpm(double delta); // arrow click ±1 (one undo step)
    };

public: // TransportBar's own public section (re-opened after the nested class)
    TransportBar(Engine& engine, ProjectManager& projectManager);
    ~TransportBar() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void timerCallback() override;

private:
    Engine& engine;
    ProjectManager& projectManager;
    TransportButton playBtn{"Play", TransportButton::Icon::Play};
    TransportButton pauseBtn{"Pause", TransportButton::Icon::Pause};
    TransportButton stopBtn{"Stop", TransportButton::Icon::Stop};
    TransportButton loopBtn{"Loop", TransportButton::Icon::Loop};
    BpmSpinBox bpmSpinBox;
    juce::Label bpmLabel;
    juce::Label positionLabel;

    void applyPositionText(const juce::String& text);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TransportBar)
};
