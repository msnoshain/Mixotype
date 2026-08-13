#include "WelcomePage.h"
#include "../MixotypeLookAndFeel.h"
#include "../UiHelpers.h"

namespace
{
    // Welcome-page content sizes (UiDesign.md §8.7, 4px grid).
    // Logo = headline font size × 2.625 (user feedback: 70px logo was too small
    // → 105px; 28px headline was too small → fontTitle is now 40px).
    constexpr int logoSize = 105;     // product icon (2.625 × fontTitle)
    constexpr int pageMargin = MixotypeLookAndFeel::space8; // top-left page margin
    constexpr int buttonWidth = 160;
    constexpr int buttonHeight = 36;
}

//==============================================================================
// WelcomePage

WelcomePage::WelcomePage()
{
    newProjectButton.setButtonText(juce::translate("New Project"));
    // Primary action: keep the toggle "on" so the LAF paints the accent
    // background, but make clicking an action rather than a state switch
    // (same idiom as the plugin browser's active tabs).
    newProjectButton.setToggleState(true, juce::dontSendNotification);
    newProjectButton.setClickingTogglesState(false);
    newProjectButton.setColour(juce::TextButton::textColourOffId, MixotypeLookAndFeel::textOnAccent());
    newProjectButton.setColour(juce::TextButton::textColourOnId, MixotypeLookAndFeel::textOnAccent());
    newProjectButton.onClick = [this] { if (onNewProject != nullptr) onNewProject(); };
    addAndMakeVisible(newProjectButton);

    openProjectButton.setButtonText(juce::translate("Open Project"));
    openProjectButton.onClick = [this] { if (onOpenProject != nullptr) onOpenProject(); };
    addAndMakeVisible(openProjectButton);
}

void WelcomePage::refreshTexts()
{
    newProjectButton.setButtonText(juce::translate("New Project"));
    openProjectButton.setButtonText(juce::translate("Open Project"));
    repaint(); // the greeting is translated at paint time
}

WelcomePage::Layout WelcomePage::computeLayout() const
{
    const auto area = getLocalBounds();
    Layout l;

    // Top-left corner: logo placeholder with the headline next to it, both on
    // the same line (the logo is as tall as the headline).
    l.logoBox = { area.getX() + pageMargin, area.getY() + pageMargin, logoSize, logoSize };
    // Greeting sits 32px (space8) right of the logo — 4× the original 8px
    // gap (user feedback: too cramped next to the enlarged logo).
    l.greetingArea = { l.logoBox.getRight() + MixotypeLookAndFeel::space8,
                       l.logoBox.getY(),
                       area.getWidth() - pageMargin - logoSize - MixotypeLookAndFeel::space8,
                       logoSize };

    // Buttons: two stacked rows, horizontally centred, vertically centred in
    // the space below the title row.
    const int columnHeight = buttonHeight * 2 + MixotypeLookAndFeel::space3;
    const int restTop = l.logoBox.getBottom() + MixotypeLookAndFeel::space8;
    const int buttonsTop = restTop
        + juce::jmax(0, (area.getHeight() - restTop) / 2 - columnHeight / 2);
    const int x = area.getX() + (area.getWidth() - buttonWidth) / 2;
    l.newButtonBounds = { x, buttonsTop, buttonWidth, buttonHeight };
    l.openButtonBounds = { x, buttonsTop + buttonHeight + MixotypeLookAndFeel::space3,
                           buttonWidth, buttonHeight };
    return l;
}

void WelcomePage::paint(juce::Graphics& g)
{
    g.fillAll(MixotypeLookAndFeel::backgroundColour);
    const auto layout = computeLayout();

    // Product icon (the embedded logo, src/Assets/logo.png): a square with its own
    // dark background, drawn 1:1 into the logo box (as tall as the headline). The
    // pre-scaled (per-size cached) variant is used so no renderer downscaling —
    // which would leave visible jaggies at 105px — is needed on paint.
    const auto& icon = MixotypeLookAndFeel::getAppIcon(layout.logoBox.getWidth());
    if (icon.isValid())
        g.drawImageWithin(icon, layout.logoBox.getX(), layout.logoBox.getY(),
                          layout.logoBox.getWidth(), layout.logoBox.getHeight(),
                          juce::RectanglePlacement::stretchToFit, false);

    // Headline greeting, vertically centred on the logo line.
    g.setFont(MixotypeLookAndFeel::uiFont(MixotypeLookAndFeel::fontTitle, juce::Font::bold));
    g.setColour(MixotypeLookAndFeel::textColour);
    g.drawText(getGreeting(), layout.greetingArea, juce::Justification::centredLeft);
}

void WelcomePage::resized()
{
    const auto layout = computeLayout();
    newProjectButton.setBounds(layout.newButtonBounds);
    openProjectButton.setBounds(layout.openButtonBounds);
}

juce::String WelcomePage::getGreeting()
{
    const int hour = juce::Time::getCurrentTime().getHours();
    juce::String greeting;
    if (hour >= 5 && hour < 12)       greeting = juce::translate("Good morning");
    else if (hour >= 12 && hour < 18) greeting = juce::translate("Good afternoon");
    else                              greeting = juce::translate("Good evening");

    const auto userName = juce::SystemStats::getFullUserName().trim();
    return userName.isEmpty() ? greeting : greeting + ", " + userName;
}
