#include "ColorPicker.h"
#include "../../Utils/TrackColor.h"

namespace
{
    // Preset grid layout (UI_DESIGN.md §8.6): 28×28 swatches, 4 columns, 5px
    // margin. Shared by the constructor (picker size) and resized (bounds).
    constexpr int swatchSize = 28;
    constexpr int columns = 4;
    constexpr int margin = 5;

    class Swatch : public juce::Component
    {
    public:
        explicit Swatch(juce::Colour c) : colour(c)
        {
            setOpaque(true);
            setMouseCursor(juce::MouseCursor::PointingHandCursor);
        }

        void paint(juce::Graphics& g) override
        {
            g.fillAll(colour);
            g.setColour(juce::Colours::white.withAlpha(0.3f));
            g.drawRect(getLocalBounds(), 1);
        }

        void mouseDown(const juce::MouseEvent&) override
        {
            if (onPick != nullptr)
                onPick(colour);
        }

        std::function<void(juce::Colour)> onPick;

    private:
        juce::Colour colour;
    };
}

ColorPicker::ColorPicker(std::function<void(juce::Colour)> onPick)
{
    const auto palette = TrackColor::getPresetPalette();

    for (int i = 0; i < palette.size(); ++i)
    {
        auto* swatch = new Swatch(palette[i]);
        swatch->onPick = onPick;
        swatches.add(swatch);
        addAndMakeVisible(swatch);
    }

    // Rows derived from the palette size so the picker grows with the palette.
    const int rows = (palette.size() + columns - 1) / columns;
    setSize(columns * swatchSize + 10, rows * swatchSize + 10);
}

void ColorPicker::resized()
{
    // Grid layout (the palette is laid out columns-wide, row by row). The
    // old single-row removeFromLeft loop left every swatch past the first
    // column at a zero-width bounds.
    for (int i = 0; i < swatches.size(); ++i)
    {
        swatches[i]->setBounds(margin + (i % columns) * swatchSize,
                               margin + (i / columns) * swatchSize,
                               swatchSize, swatchSize);
    }
}
