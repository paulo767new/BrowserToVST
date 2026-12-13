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

/** Circle with an "i": opens the version and diagnostics panel. */
class InfoButton final : public juce::Button
{
public:
    InfoButton();

    void paintButton (juce::Graphics&, bool shouldDrawButtonAsHighlighted,
                      bool shouldDrawButtonAsDown) override;
};

/** Overlay listing a set of URLs (favorites or history), with a search field. */
class UrlListPanel final : public juce::Component,
                           private juce::ListBoxModel
{
public:
    UrlListPanel (const juce::String& panelTitle,
                  const juce::String& emptyMessage,
                  const juce::String& noMatchMessage,
                  bool withClearButton);

    void setUrls (const juce::StringArray& urls);
    void clearSearch();
    void focusSearch();

    void paint (juce::Graphics& g) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;

    std::function<void (const juce::String&)> onChoose;
    std::function<void()> onClose;
    std::function<void()> onClear;

private:
    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics& g, int width, int height,
                           bool rowIsSelected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;

    void applyFilter();

    juce::StringArray allUrls;
    juce::StringArray visibleUrls;

    juce::String emptyText;
    juce::String noMatchText;
    bool showClear = false;

    juce::Label title;
    juce::TextEditor searchBox;
    juce::ListBox list { "urls", this };
    juce::TextButton clearButton { "Clear" };
    juce::TextButton closeButton { "Close" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UrlListPanel)
};

/** Overlay with the plugin name, its version and diagnostic text, plus a copy
    button so the whole block can be pasted into a GitHub issue.
*/
class InfoPanel final : public juce::Component,
                        private juce::Timer
{
public:
    InfoPanel();

    void setInfoText (const juce::String& text);

    void paint (juce::Graphics& g) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;

    std::function<void()> onClose;

    /** Returns the text the copy button puts on the clipboard, so the editor can
        append the CEF log to the diagnostics above.
    */
    std::function<juce::String()> getCopyText;

private:
    void timerCallback() override;

    juce::Label title { {}, "About BrowserToVST" };
    juce::TextEditor info;
    juce::TextButton copyButton { "Copy debug info" };
    juce::TextButton closeButton { "Close" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (InfoPanel)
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
    /** Which overlay is covering the browser, if any. */
    enum class OverlayPanel { none, favorites, history, info };

    void timerCallback() override;
    void syncBrowserWindow();
    void updateBrowserBounds();
    void refreshToolbar();
    void updateStarState();
    void navigateTo (const juce::String& url);

    void toggleFavoritesPanel();
    void toggleHistoryPanel();
    void toggleInfoPanel();
    void setOverlayPanel (OverlayPanel panel);

    /** Name, version and everything useful when reporting a bug. */
    juce::String buildDebugInfo() const;

    /** The diagnostics above plus the tail of cef_debug.log. */
    juce::String buildCopyText() const;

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
    juce::TextButton historyButton { "History" };
    juce::TextButton uboButton { "uBO" };
    InfoButton infoButton;
    juce::TextEditor urlBar;

    UrlListPanel favoritesPanel { "Favorites",
                                  "No favorites yet - use the star in the toolbar",
                                  "No favorites match your search",
                                  false };

    UrlListPanel historyPanel { "History",
                                "No history yet - pages you visit show up here",
                                "No history matches your search",
                                true };

    InfoPanel infoPanel;

    OverlayPanel openPanel = OverlayPanel::none;

    bool browserRequested = false;
    bool browserFocused = false;
    juce::Rectangle<int> lastAppliedBounds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BrowserToVSTAudioProcessorEditor)
};
