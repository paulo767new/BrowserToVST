#include "PluginEditor.h"

#include "CefRuntimeManager.h"
#include "include/cef_version.h"

#include <cmath>
#include <functional>
#include <utility>

namespace
{
    void styleToolbarButton (juce::Button& button, const juce::String& tooltip)
    {
        button.setTooltip (tooltip);
        button.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b2b2b));
        button.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3c3c3c));
        button.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
        button.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    }

    juce::Path makeStarPath (juce::Point<float> centre, float outerRadius)
    {
        const float innerRadius = outerRadius * 0.45f;

        juce::Path star;

        for (int i = 0; i < 10; ++i)
        {
            const float angle = juce::MathConstants<float>::pi * (float) i / 5.0f
                                  - juce::MathConstants<float>::halfPi;
            const float radius = (i % 2 == 0) ? outerRadius : innerRadius;
            const float x = centre.x + std::cos (angle) * radius;
            const float y = centre.y + std::sin (angle) * radius;

            if (i == 0)
                star.startNewSubPath (x, y);
            else
                star.lineTo (x, y);
        }

        star.closeSubPath();
        return star;
    }
}

//==============================================================================
StarButton::StarButton()
    : juce::Button ("Favorite")
{
    setTooltip ("Add the current page to favorites");
}

void StarButton::paintButton (juce::Graphics& g, bool shouldDrawButtonAsHighlighted,
                              bool shouldDrawButtonAsDown)
{
    const auto bounds = getLocalBounds().toFloat().reduced (3.0f);
    const auto star = makeStarPath (bounds.getCentre(),
                                    juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f);

    if (getToggleState())
    {
        g.setColour (juce::Colour (0xffffc94d));
        g.fillPath (star);
    }
    else
    {
        g.setColour (juce::Colour (shouldDrawButtonAsHighlighted || shouldDrawButtonAsDown
                                       ? 0xffefefef
                                       : 0xffbfbfbf));
        g.strokePath (star, juce::PathStrokeType (1.4f,
                                                  juce::PathStrokeType::mitered,
                                                  juce::PathStrokeType::rounded));
    }
}

//==============================================================================
InfoButton::InfoButton()
    : juce::Button ("Info")
{
    setTooltip ("Version, diagnostics and a copy button for bug reports");
}

void InfoButton::paintButton (juce::Graphics& g, bool shouldDrawButtonAsHighlighted,
                              bool shouldDrawButtonAsDown)
{
    const auto bounds = getLocalBounds().toFloat().reduced (4.0f);
    const auto centre = bounds.getCentre();
    const auto radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;

    g.setColour (getToggleState() ? juce::Colour (0xff9ecbff)
                                  : juce::Colour (shouldDrawButtonAsHighlighted || shouldDrawButtonAsDown
                                                      ? 0xffefefef
                                                      : 0xffbfbfbf));

    g.drawEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f, 1.3f);

    g.setFont (juce::Font (juce::FontOptions (juce::jmax (9.0f, radius * 1.6f), juce::Font::bold)));
    g.drawFittedText ("i", getLocalBounds(), juce::Justification::centred, 1);
}

//==============================================================================
UrlListPanel::UrlListPanel (const juce::String& panelTitle,
                            const juce::String& emptyMessage,
                            const juce::String& noMatchMessage,
                            bool withClearButton)
    : emptyText (emptyMessage), noMatchText (noMatchMessage), showClear (withClearButton)
{
    setOpaque (true);
    setWantsKeyboardFocus (true);

    title.setText (panelTitle, juce::dontSendNotification);
    title.setFont (juce::Font (juce::FontOptions (18.0f, juce::Font::bold)));
    title.setColour (juce::Label::textColourId, juce::Colours::white);
    title.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (title);

    searchBox.setMultiLine (false);
    searchBox.setReturnKeyStartsNewLine (false);
    searchBox.setFont (juce::Font (juce::FontOptions (14.0f)));
    searchBox.setTextToShowWhenEmpty ("Search " + panelTitle.toLowerCase(), juce::Colours::grey);
    searchBox.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff1b1b1b));
    searchBox.setColour (juce::TextEditor::textColourId, juce::Colours::white);
    searchBox.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff3a3a3a));
    searchBox.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (0xff5a5a5a));
    searchBox.onTextChange = [this] { applyFilter(); };
    addAndMakeVisible (searchBox);

    list.setRowHeight (28);
    list.setColour (juce::ListBox::backgroundColourId, juce::Colour (0xff171717));
    list.setColour (juce::ListBox::outlineColourId, juce::Colour (0xff333333));
    list.setOutlineThickness (1);
    addAndMakeVisible (list);

    styleToolbarButton (closeButton, "Close the " + panelTitle.toLowerCase() + " list");
    closeButton.onClick = [this]
    {
        if (onClose != nullptr)
            onClose();
    };
    addAndMakeVisible (closeButton);

    styleToolbarButton (clearButton, "Remove every page from the " + panelTitle.toLowerCase() + " list");
    clearButton.onClick = [this]
    {
        searchBox.clear();

        if (onClear != nullptr)
            onClear();
    };
    clearButton.setVisible (showClear);
    addAndMakeVisible (clearButton);
}

void UrlListPanel::setUrls (const juce::StringArray& urls)
{
    allUrls = urls;
    applyFilter();
}

void UrlListPanel::clearSearch()
{
    searchBox.clear();
    applyFilter();
}

void UrlListPanel::focusSearch()
{
    searchBox.grabKeyboardFocus();
}

void UrlListPanel::applyFilter()
{
    const auto query = searchBox.getText().trim();

    visibleUrls.clearQuick();

    for (const auto& url : allUrls)
        if (query.isEmpty() || url.containsIgnoreCase (query))
            visibleUrls.add (url);

    list.updateContent();
    list.repaint();
}

void UrlListPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff121212));

    g.setColour (juce::Colour (0xff2a2a2a));
    g.fillRect (getLocalBounds().removeFromTop (52));

    g.setColour (juce::Colour (0xff3a3a3a));
    g.drawHorizontalLine (51, 0.0f, (float) getWidth());

    if (visibleUrls.isEmpty())
    {
        g.setColour (juce::Colours::grey);
        g.setFont (juce::Font (juce::FontOptions (14.0f)));
        g.drawFittedText (allUrls.isEmpty() ? emptyText : noMatchText,
                          getLocalBounds().reduced (16).withTrimmedTop (110),
                          juce::Justification::centredTop, 2);
    }
}

void UrlListPanel::resized()
{
    auto area = getLocalBounds().reduced (16);
    auto header = area.removeFromTop (20);

    closeButton.setBounds (header.removeFromRight (70).expanded (0, 5));
    header.removeFromRight (8);

    if (showClear)
    {
        clearButton.setBounds (header.removeFromRight (68).expanded (0, 5));
        header.removeFromRight (8);
    }

    title.setBounds (header);

    area.removeFromTop (18);
    searchBox.setBounds (area.removeFromTop (28));
    area.removeFromTop (10);
    list.setBounds (area);
}

bool UrlListPanel::keyPressed (const juce::KeyPress& key)
{
    if (key.getKeyCode() == juce::KeyPress::escapeKey)
    {
        if (onClose != nullptr)
            onClose();

        return true;
    }

    return false;
}

int UrlListPanel::getNumRows()
{
    return visibleUrls.size();
}

void UrlListPanel::paintListBoxItem (int row, juce::Graphics& g, int width, int height,
                                       bool rowIsSelected)
{
    if (! juce::isPositiveAndBelow (row, visibleUrls.size()))
        return;

    if (rowIsSelected)
    {
        g.setColour (juce::Colour (0xff2f3b4a));
        g.fillRect (0, 0, width, height);
    }

    g.setColour (juce::Colours::white);
    g.setFont (juce::Font (juce::FontOptions (14.0f)));
    g.drawFittedText (visibleUrls[row], 10, 0, width - 20, height,
                      juce::Justification::centredLeft, 1);
}

void UrlListPanel::listBoxItemClicked (int row, const juce::MouseEvent&)
{
    if (! juce::isPositiveAndBelow (row, visibleUrls.size()))
        return;

    if (onChoose != nullptr)
        onChoose (visibleUrls[row]);
}

//==============================================================================
InfoPanel::InfoPanel()
{
    setOpaque (true);
    setWantsKeyboardFocus (true);

    title.setFont (juce::Font (juce::FontOptions (18.0f, juce::Font::bold)));
    title.setColour (juce::Label::textColourId, juce::Colours::white);
    title.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (title);

    info.setMultiLine (true);
    info.setReadOnly (true);
    info.setScrollbarsShown (true);
    info.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(),
                                                 13.0f, juce::Font::plain)));
    info.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff171717));
    info.setColour (juce::TextEditor::textColourId, juce::Colours::white);
    info.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff333333));
    addAndMakeVisible (info);

    styleToolbarButton (copyButton, "Copy this text and paste it in a GitHub issue");
    copyButton.onClick = [this]
    {
        juce::SystemClipboard::copyTextToClipboard (getCopyText != nullptr ? getCopyText()
                                                                          : info.getText());
        copyButton.setButtonText ("Copied to clipboard");
        startTimer (1500);
    };
    addAndMakeVisible (copyButton);

    styleToolbarButton (closeButton, "Close this panel");
    closeButton.onClick = [this]
    {
        if (onClose != nullptr)
            onClose();
    };
    addAndMakeVisible (closeButton);
}

void InfoPanel::setInfoText (const juce::String& text)
{
    info.setText (text, false);
    info.setCaretPosition (0);
    info.moveCaretToTop (false);
}

void InfoPanel::timerCallback()
{
    stopTimer();
    copyButton.setButtonText ("Copy debug info");
}

void InfoPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff121212));

    g.setColour (juce::Colour (0xff2a2a2a));
    g.fillRect (getLocalBounds().removeFromTop (52));

    g.setColour (juce::Colour (0xff3a3a3a));
    g.drawHorizontalLine (51, 0.0f, (float) getWidth());
}

void InfoPanel::resized()
{
    auto area = getLocalBounds().reduced (16);
    auto header = area.removeFromTop (20);

    closeButton.setBounds (header.removeFromRight (70).expanded (0, 5));
    header.removeFromRight (8);
    copyButton.setBounds (header.removeFromRight (150).expanded (0, 5));
    header.removeFromRight (8);
    title.setBounds (header);

    area.removeFromTop (18);
    info.setBounds (area);
}

bool InfoPanel::keyPressed (const juce::KeyPress& key)
{
    if (key.getKeyCode() == juce::KeyPress::escapeKey)
    {
        if (onClose != nullptr)
            onClose();

        return true;
    }

    return false;
}

//==============================================================================
BrowserToVSTAudioProcessorEditor::BrowserToVSTAudioProcessorEditor (BrowserToVSTAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    setOpaque (true);
    setWantsKeyboardFocus (true);

    const auto configureButton = [this] (juce::TextButton& button,
                                        const juce::String& tooltip,
                                        std::function<void()> onClick)
    {
        styleToolbarButton (button, tooltip);
        button.onClick = std::move (onClick);
        addAndMakeVisible (button);
    };

    configureButton (backButton, "Back", [this]
    {
        if (browserHandler != nullptr)
            browserHandler->goBack();
    });

    configureButton (forwardButton, "Forward", [this]
    {
        if (browserHandler != nullptr)
            browserHandler->goForward();
    });

    configureButton (reloadButton, "Reload the current page", [this]
    {
        if (browserHandler != nullptr)
            browserHandler->reload();
    });

    configureButton (homeButton, "Back to google.com", [this]
    {
        navigateTo (BrowserToVSTAudioProcessor::defaultUrl);
    });

    configureButton (favoritesButton, "Show the favorites list", [this]
    {
        toggleFavoritesPanel();
    });

    configureButton (historyButton, "Show the pages you visited", [this]
    {
        toggleHistoryPanel();
    });

    infoButton.onClick = [this] { toggleInfoPanel(); };
    addAndMakeVisible (infoButton);

    configureButton (uboButton, "Open the uBlock Lite dashboard and raise the blocking level", [this]
    {
        const auto url = CefRuntimeManager::getInstance().getUblockLitePageUrl ("dashboard.html");

        if (url.isEmpty())
        {
            juce::Logger::writeToLog ("BrowserToVST: uBlock Lite is not bundled with this build.");
            return;
        }

        navigateTo (url);
    });

    starButton.onClick = [this]
    {
        processor.toggleFavorite (processor.getCurrentUrl());
        updateStarState();

        if (openPanel == OverlayPanel::favorites)
            favoritesPanel.setUrls (processor.getFavorites());
    };
    addAndMakeVisible (starButton);

    urlBar.setMultiLine (false);
    urlBar.setReturnKeyStartsNewLine (false);
    urlBar.setFont (juce::Font (juce::FontOptions (14.0f)));
    urlBar.setTextToShowWhenEmpty ("Search Google or type a URL", juce::Colours::grey);
    urlBar.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff1b1b1b));
    urlBar.setColour (juce::TextEditor::textColourId, juce::Colours::white);
    urlBar.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff3a3a3a));
    urlBar.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (0xff5a5a5a));
    urlBar.setText (processor.getCurrentUrl(), juce::dontSendNotification);
    urlBar.onReturnKey = [this] { navigateTo (urlBar.getText()); };
    addAndMakeVisible (urlBar);

    // The overlays are only shown while the native browser window is hidden.
    addChildComponent (favoritesPanel);
    addChildComponent (historyPanel);
    addChildComponent (infoPanel);
    favoritesPanel.setVisible (false);
    historyPanel.setVisible (false);
    infoPanel.setVisible (false);

    favoritesPanel.onChoose = [this] (const juce::String& url)
    {
        setOverlayPanel (OverlayPanel::none);
        navigateTo (url);
    };

    favoritesPanel.onClose = [this] { setOverlayPanel (OverlayPanel::none); };

    historyPanel.onChoose = [this] (const juce::String& url)
    {
        setOverlayPanel (OverlayPanel::none);
        navigateTo (url);
    };

    historyPanel.onClose = [this] { setOverlayPanel (OverlayPanel::none); };

    historyPanel.onClear = [this]
    {
        processor.clearHistory();
        historyPanel.setUrls (processor.getHistory());
    };

    infoPanel.onClose = [this] { setOverlayPanel (OverlayPanel::none); };
    infoPanel.getCopyText = [this] { return buildCopyText(); };

    setSize (1024, 720);
    setResizable (true, true);

    if (auto* boundsConstrainer = getConstrainer())
        boundsConstrainer->setMinimumSize (640, 480);

    startTimer (100);
}

BrowserToVSTAudioProcessorEditor::~BrowserToVSTAudioProcessorEditor()
{
    stopTimer();

    if (browserHandler != nullptr)
        browserHandler->shutDown();

    browserHandler = nullptr;
}

//==============================================================================
void BrowserToVSTAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff121212));

    auto toolbar = getLocalBounds().removeFromTop (toolbarHeight);
    g.setColour (juce::Colour (0xff2a2a2a));
    g.fillRect (toolbar);

    g.setColour (juce::Colour (0xff3a3a3a));
    g.drawHorizontalLine (toolbarHeight - 1, 0.0f, (float) getWidth());
}

void BrowserToVSTAudioProcessorEditor::resized()
{
    auto toolbar = getLocalBounds().removeFromTop (toolbarHeight).reduced (2);

    backButton.setBounds (toolbar.removeFromLeft (28));
    toolbar.removeFromLeft (2);
    forwardButton.setBounds (toolbar.removeFromLeft (28));
    toolbar.removeFromLeft (2);
    reloadButton.setBounds (toolbar.removeFromLeft (56));
    toolbar.removeFromLeft (2);
    homeButton.setBounds (toolbar.removeFromLeft (48));
    toolbar.removeFromLeft (2);
    starButton.setBounds (toolbar.removeFromLeft (26));
    toolbar.removeFromLeft (2);
    uboButton.setBounds (toolbar.removeFromLeft (44));
    toolbar.removeFromLeft (2);
    infoButton.setBounds (toolbar.removeFromRight (26));
    toolbar.removeFromRight (4);
    favoritesButton.setBounds (toolbar.removeFromRight (86));
    toolbar.removeFromRight (4);
    historyButton.setBounds (toolbar.removeFromRight (72));
    toolbar.removeFromRight (4);

    urlBar.setBounds (toolbar);

    favoritesPanel.setBounds (getLocalBounds().withTrimmedTop (toolbarHeight));
    historyPanel.setBounds (getLocalBounds().withTrimmedTop (toolbarHeight));
    infoPanel.setBounds (getLocalBounds().withTrimmedTop (toolbarHeight));

    updateBrowserBounds();
}

void BrowserToVSTAudioProcessorEditor::moved()
{
    updateBrowserBounds();
}

//==============================================================================
juce::Rectangle<int> BrowserToVSTAudioProcessorEditor::getBrowserPhysicalBounds() const
{
    auto* peer = getPeer();

    if (peer == nullptr)
        return {};

    const auto browserArea = getLocalBounds().withTrimmedTop (toolbarHeight);
    const auto screenRect = getScreenBounds();
    const auto hostRect = peer->getComponent().getScreenBounds();

    // Physical pixels relative to the window that hosts the editor.
    const auto relative = browserArea.translated (screenRect.getX() - hostRect.getX(),
                                                  screenRect.getY() - hostRect.getY());

    double scale = 1.0;

    if (auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (screenRect))
        scale = display->scale;

    return { juce::roundToInt (relative.getX() * scale),
             juce::roundToInt (relative.getY() * scale),
             juce::roundToInt (relative.getWidth() * scale),
             juce::roundToInt (relative.getHeight() * scale) };
}

void BrowserToVSTAudioProcessorEditor::updateBrowserBounds()
{
    if (browserHandler == nullptr || ! browserRequested || openPanel != OverlayPanel::none)
        return;

    const auto bounds = getBrowserPhysicalBounds();

    if (bounds.isEmpty() || bounds == lastAppliedBounds)
        return;

    browserHandler->setBrowserBounds (bounds);
    lastAppliedBounds = bounds;
}

void BrowserToVSTAudioProcessorEditor::syncBrowserWindow()
{
    auto* peer = getPeer();

    if (peer == nullptr)
        return;

    if (browserHandler == nullptr)
        browserHandler = new CefBrowserHandler (processor);

    if (! browserRequested)
    {
        const double sampleRate = processor.getSampleRate() > 0.0 ? processor.getSampleRate() : 48000.0;
        browserHandler->setHostSampleRate (sampleRate);

        const auto bounds = getBrowserPhysicalBounds();
        lastAppliedBounds = bounds;

        // The uBlock Lite dashboard lives on a chrome-extension:// URL; it must
        // never come back as the page this session restores.
        auto initialUrl = processor.getCurrentUrl();

        if (initialUrl.startsWithIgnoreCase ("chrome-extension://")
            || initialUrl.startsWithIgnoreCase ("data:"))
            initialUrl = BrowserToVSTAudioProcessor::defaultUrl;

        browserRequested = browserHandler->createBrowser (peer->getNativeHandle(),
                                                          initialUrl,
                                                          bounds);
        return;
    }

    // While a list overlay is up the native window is hidden; replacing its
    // bounds or stealing focus back would fight the overlay.
    if (openPanel != OverlayPanel::none)
        return;

    const auto bounds = getBrowserPhysicalBounds();

    if (bounds != lastAppliedBounds)
    {
        browserHandler->setBrowserBounds (bounds);
        lastAppliedBounds = bounds;
    }

    if (! browserFocused && browserHandler->isBrowserCreated())
    {
        // Hand keyboard focus to Chromium so Space starts/stops playback.
        browserHandler->focusBrowser();
        browserFocused = true;
    }
}

void BrowserToVSTAudioProcessorEditor::refreshToolbar()
{
    if (! urlBar.hasKeyboardFocus (true))
    {
        const auto url = processor.getCurrentUrl();

        if (urlBar.getText() != url)
            urlBar.setText (url, juce::dontSendNotification);
    }

    backButton.setEnabled (browserHandler != nullptr && browserHandler->canGoBack());
    forwardButton.setEnabled (browserHandler != nullptr && browserHandler->canGoForward());

    updateStarState();
}

void BrowserToVSTAudioProcessorEditor::updateStarState()
{
    const auto isFavorite = processor.isFavoriteUrl (processor.getCurrentUrl());

    if (starButton.getToggleState() != isFavorite)
        starButton.setToggleState (isFavorite, juce::dontSendNotification);
}

void BrowserToVSTAudioProcessorEditor::timerCallback()
{
    syncBrowserWindow();
    refreshToolbar();
}

//==============================================================================
void BrowserToVSTAudioProcessorEditor::navigateTo (const juce::String& url)
{
    const auto trimmed = url.trim();

    if (trimmed.isEmpty())
        return;

    processor.setCurrentUrl (trimmed);

    if (browserHandler != nullptr)
        browserHandler->loadUrl (trimmed);

    if (! urlBar.hasKeyboardFocus (true))
        urlBar.setText (processor.getCurrentUrl(), juce::dontSendNotification);
}

void BrowserToVSTAudioProcessorEditor::toggleFavoritesPanel()
{
    setOverlayPanel (openPanel == OverlayPanel::favorites ? OverlayPanel::none
                                                          : OverlayPanel::favorites);
}

void BrowserToVSTAudioProcessorEditor::toggleHistoryPanel()
{
    setOverlayPanel (openPanel == OverlayPanel::history ? OverlayPanel::none
                                                       : OverlayPanel::history);
}

void BrowserToVSTAudioProcessorEditor::toggleInfoPanel()
{
    setOverlayPanel (openPanel == OverlayPanel::info ? OverlayPanel::none
                                                     : OverlayPanel::info);
}

juce::String BrowserToVSTAudioProcessorEditor::buildDebugInfo() const
{
    const auto& runtime = CefRuntimeManager::getInstance();
    const auto hostRate = processor.getSampleRate();

    juce::String text;
    text << "BrowserToVST " << JucePlugin_VersionString << "\n";
    text << "Build: " << __DATE__ << " " << __TIME__
         << " (MSVC " << juce::String ((int) _MSC_VER) << ", x64)\n";
    text << juce::SystemStats::getJUCEVersion() << "\n";
    text << "CEF: " << CEF_VERSION << "\n";
    text << "OS: " << juce::SystemStats::getOperatingSystemName() << "\n";
    text << "Host sample rate: " << (hostRate > 0.0 ? juce::String (hostRate, 1) + " Hz"
                                                    : juce::String ("not prepared")) << "\n";
    text << "Chromium sample rate: " << juce::String (processor.getCefSampleRate(), 1) << " Hz\n";
    text << "CEF initialised: " << (runtime.isInitialised() ? "yes" : "no") << "\n";
    text << "Current URL: " << processor.getCurrentUrl() << "\n";
    text << "Favorites: " << processor.getFavorites().size()
         << "   History: " << processor.getHistory().size() << "\n";
    text << "Profile: " << runtime.getCacheDirectory().getFullPathName() << "\n";
    text << "Log: " << runtime.getCacheDirectory().getChildFile ("cef_debug.log").getFullPathName() << "\n";

    return text;
}

juce::String BrowserToVSTAudioProcessorEditor::buildCopyText() const
{
    auto text = buildDebugInfo();

    const auto logFile = CefRuntimeManager::getInstance()
                             .getCacheDirectory().getChildFile ("cef_debug.log");

    text << "\n----- cef_debug.log -----\n";

    if (! logFile.existsAsFile())
        return text + "(no log file at " + logFile.getFullPathName() + ")\n";

    auto logText = logFile.loadFileAsString();

    if (logText.isEmpty())
        return text + "(the log file is empty)\n";

    // Keep the clipboard sensible: the end of the log is what matters.
    constexpr int maxLogCharacters = 200000;

    if (logText.length() > maxLogCharacters)
        logText = "(only the last " + juce::String (maxLogCharacters) + " characters)\n"
                    + logText.substring (logText.length() - maxLogCharacters);

    return text + logText;
}

void BrowserToVSTAudioProcessorEditor::setOverlayPanel (OverlayPanel panel)
{
    if (openPanel == panel)
        return;

    openPanel = panel;

    favoritesButton.setToggleState (panel == OverlayPanel::favorites, juce::dontSendNotification);
    historyButton.setToggleState (panel == OverlayPanel::history, juce::dontSendNotification);
    infoButton.setToggleState (panel == OverlayPanel::info, juce::dontSendNotification);

    const auto showingFavorites = panel == OverlayPanel::favorites;
    const auto showingHistory = panel == OverlayPanel::history;
    const auto showingInfo = panel == OverlayPanel::info;

    favoritesPanel.setVisible (showingFavorites);
    historyPanel.setVisible (showingHistory);
    infoPanel.setVisible (showingInfo);

    if (showingFavorites || showingHistory || showingInfo)
    {
        if (showingInfo)
        {
            infoPanel.setInfoText (buildDebugInfo());
            infoPanel.setBounds (getLocalBounds().withTrimmedTop (toolbarHeight));
            infoPanel.toFront (false);
        }
        else
        {
            auto& panelToShow = showingFavorites ? favoritesPanel : historyPanel;

            panelToShow.setUrls (showingFavorites ? processor.getFavorites()
                                                  : processor.getHistory());
            panelToShow.clearSearch();
            panelToShow.setBounds (getLocalBounds().withTrimmedTop (toolbarHeight));
            panelToShow.toFront (false);
            panelToShow.focusSearch();
        }

        // A native child HWND always paints above the JUCE hierarchy, so the
        // browser has to be hidden for the overlay to be visible.
        if (browserHandler != nullptr)
            browserHandler->setBrowserVisible (false);
    }
    else
    {
        if (browserHandler != nullptr)
        {
            browserHandler->setBrowserVisible (true);
            lastAppliedBounds = {};
            browserFocused = false;
            updateBrowserBounds();
        }

        grabKeyboardFocus();
    }
}

bool BrowserToVSTAudioProcessorEditor::keyPressed (const juce::KeyPress& key)
{
    if (openPanel != OverlayPanel::none)
        return false;

    if (browserHandler == nullptr)
        return false;

    auto* hwnd = static_cast<HWND> (browserHandler->getBrowserWindowHandle());

    if (hwnd == nullptr)
        return false;

    // The browser is a native child window, so it normally gets key events
    // directly. When focus sits on the toolbar (after using the URL bar or a
    // button) forward the key so Space still toggles Songsterr's transport.
    const auto vk = (WPARAM) juce::jlimit (1, 255, key.getKeyCode());
    const bool shift = key.getModifiers().isShiftDown();

    if (shift)
        PostMessage (hwnd, WM_KEYDOWN, VK_SHIFT, 0);

    PostMessage (hwnd, WM_KEYDOWN, vk, 0);

    if (shift)
        PostMessage (hwnd, WM_KEYUP, VK_SHIFT, 0);

    PostMessage (hwnd, WM_KEYUP, vk, 0);

    return true;
}
