#pragma once

#include "CefBrowserHandler.h"
#include "PluginProcessor.h"

#include <juce_gui_extra/juce_gui_extra.h>

#include <functional>

/** Five-point star button: filled when the current page is a favourite. */
class StarButton final : public juce::Button
{
public:
    StarButton();

    void paintButton (juce::Graphics&, bool shouldDrawButtonAsHighlighted,
                      bool shouldDrawButtonAsDown) override;
};

/** Overlay listing favourites, with a search field. */
class FavoritesPanel final : public juce::Component,
                             private juce::ListBoxModel
{
public:
    FavoritesPanel();

    void setFavourites (const juce::StringArray& urls);
    void clearSearch();
    void focusSearch();

    void paint (juce::Graphics& g) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;

    std::function<void (const juce::String&)> onChoose;
    std::function<void()> onClose;

private:
    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics& g, int width, int height,
                           bool rowIsSelected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;

    void applyFilter();

    juce::StringArray allFavourites;
    juce::StringArray visibleFavourites;

    juce::Label title { {}, "Favorites" };
    juce::TextEditor searchBox;
    juce::ListBox list { "favorites", this };
    juce::TextButton closeButton { "Close" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FavoritesPanel)
};

class BrowserToVSTAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                               private juce::Timer
{
public:
    explicit BrowserToVSTAudioProcessorEditor (BrowserToVSTAudioProcessor&);
    ~BrowserToVSTAudioProcessorEditor() override;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void moved() override;
    bool keyPressed (const juce::KeyPress& key) override;

    static constexpr int toolbarHeight = 30;

private:
    void timerCallback() override;
    void syncBrowserWindow();
    void updateBrowserBounds();
    void refreshToolbar();
    void updateStarState();
    void navigateTo (const juce::String& url);

    void toggleFavoritesPanel();
    void setFavoritesPanelVisible (bool shouldShow);

    /** Editor-space bounds of the browser area, converted to physical pixels
        relative to the top-level window that hosts us (HiDPI aware).
    */
    juce::Rectangle<int> getBrowserPhysicalBounds() const;

    BrowserToVSTAudioProcessor& processor;
    CefRefPtr<CefBrowserHandler> browserHandler;

    juce::TextButton backButton { "<" };
    juce::TextButton forwardButton { ">" };
    juce::TextButton reloadButton { "Reload" };
    juce::TextButton homeButton { "Home" };
    StarButton starButton;
    juce::TextButton favoritesButton { "Favorites" };
    juce::TextButton uboButton { "uBO" };
    juce::TextEditor urlBar;

    FavoritesPanel favoritesPanel;
    bool favoritesOpen = false;

    bool browserRequested = false;
    bool browserFocused = false;
    juce::Rectangle<int> lastAppliedBounds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BrowserToVSTAudioProcessorEditor)
};
