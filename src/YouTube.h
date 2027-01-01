#pragma once
#include "Look.h"

/** YouTube's official search. Calls block, so make them on a background thread. */
namespace youtube
{
    struct Video { juce::String id, title, channel, length, thumbnail; };
    struct Results { std::vector<Video> videos; juce::String error; bool badKey = false; };

    /** The server can be swapped for a pretend one in tests. */
    Results search (const juce::String& words, const juce::String& key, const juce::String& server = "https://www.googleapis.com");
    juce::String readLength (const juce::String& iso8601);
}

/** Finds songs on YouTube and plays them in YouTube's own player. It never saves their audio. */
class YouTubePanel : public juce::Component, private juce::Timer
{
public:
    explicit YouTubePanel (juce::PropertiesFile&);
    ~YouTubePanel() override;

    void search (const juce::String& words);
    void preview (const youtube::Video&);
    void stopPreview();
    /** Ready to type: in the key box when there is no key yet, otherwise in the search box. */
    void focusInput();

    std::function<void()> onClose, onPreview;
    juce::String server { "https://www.googleapis.com" };

    const std::vector<youtube::Video>& getResults() const   { return results; }
    juce::String getMessage() const                         { return message.getText(); }
    bool isSearching() const                                { return searching; }
    bool isPreviewing() const                               { return playing.id.isNotEmpty(); }
    /** Runs a script in the player, for tests. Does nothing where there is no player. */
    void askPlayer (const juce::String& script, std::function<void (juce::String)>);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Player;
    struct Row;

    juce::PropertiesFile& settings;
    juce::ThreadPool searcher { 1 }, pictures { 3 };
    std::vector<youtube::Video> results;
    youtube::Video playing;
    bool searching = false, settingUp = false;

    juce::TextButton close { "Close" }, changeKey { "Key" }, go { "Search" }, stop { "Stop" };
    juce::TextEditor words;
    juce::Label message, nowPlaying;
    juce::Viewport view;
    juce::Component list;
    juce::OwnedArray<Row> rows;
    std::unique_ptr<Player> player;

    juce::Label steps, enableHelp, makeHelp, pasteHelp;
    juce::TextButton enableApi { "1. Turn on YouTube search" }, makeKey { "2. Create the key" }, saveKey { "Save key" };
    juce::TextEditor key;
    juce::HyperlinkButton terms, googlePrivacy, privacy;

    void timerCallback() override;
    void say (const juce::String&);
    void showSetup (bool);
    void showResults (youtube::Results);
    void openInBrowser (const youtube::Video&);
    JUCE_DECLARE_WEAK_REFERENCEABLE (YouTubePanel)
};
