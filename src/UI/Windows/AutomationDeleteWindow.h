#pragma once
#include <JuceHeader.h>
#include <functional>
#include <vector>
#include "ChromeWindow.h"
#include "../TextRefreshable.h"
#include "../../Audio/Engine.h"
#include "../../App/ProjectManager.h"

// Multi-select "delete automation curves" dialog for one track (UiDesign.md
// §8.5): lists the track's enabled automation params; the user deletes any
// subset in one action. Display names are resolved once at construction (no
// raw Track* is held), so the window is safe even if the track is deleted
// while it is open.
//
// Not self-owning: the caller keeps the window alive (it must outlive the
// menu gesture) and `onClose` is invoked on the message thread when it
// closes, so the caller can release it. Created through
// UiHelpers::showTrackContextMenu / openAutomationDeleteWindow.
class AutomationDeleteWindow : public ChromeWindow, public TextRefreshable
{
public:
    AutomationDeleteWindow(int trackId, Engine& engine, ProjectManager& pm,
                           const std::vector<juce::String>& paramIds,
                           std::function<void()> onClose);

    void closeButtonPressed() override;

    // TextRefreshable: re-applies the title, the hint and the buttons (the
    // list rows keep the names resolved at construction).
    void refreshTexts() override;

private:
    // One list row = {paramId, display name}; names are pre-resolved so the
    // model never dereferences a track pointer.
    struct ParamRow
    {
        juce::String paramId;
        juce::String displayName;
    };

    static std::vector<ParamRow> buildParamRows(int trackId, Engine& engine,
                                                const std::vector<juce::String>& paramIds);

    class ParamsModel : public juce::ListBoxModel
    {
    public:
        explicit ParamsModel(std::vector<ParamRow> rows) : rows(std::move(rows)) {}
        int getNumRows() override { return static_cast<int>(rows.size()); }
        void paintListBoxItem(int row, juce::Graphics& g, int width, int height,
                              bool rowIsSelected) override;
        const std::vector<ParamRow>& getRows() const { return rows; }
    private:
        std::vector<ParamRow> rows;
    };

    void deleteSelected();
    void dismiss();

    int trackId;
    Engine& engine;
    ProjectManager& projectManager;
    std::function<void()> onCloseCb;
    ParamsModel model;   // member: must outlive the ListBox that references it
    juce::ListBox listBox;
    juce::TextButton deleteBtn{juce::translate("Delete Selected")};
    juce::TextButton closeBtn{juce::translate("Close")};
    juce::Label* hint = nullptr; // the content panel's hint label (refreshed in place)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AutomationDeleteWindow)
};
