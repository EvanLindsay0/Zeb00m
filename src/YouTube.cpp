#include "YouTube.h"

using namespace juce;

namespace
{
    const char* const idCharacters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

    String plainText (const String& s)
    {
        return s.replace ("&lt;", "<").replace ("&gt;", ">").replace ("&quot;", "\"").replace ("&#39;", "'").replace ("&amp;", "&");
    }

    /** Returns the reply, and the HTTP status, or 0 when there was no connection. The key goes in a header so it can't end up in a logged address. */
    var ask (const URL& url, const String& key, int& status)
    {
        status = 0;
        auto stream = url.createInputStream (URL::InputStreamOptions (URL::ParameterHandling::inAddress)
                                                 .withExtraHeaders ("X-Goog-Api-Key: " + key)
                                                 .withConnectionTimeoutMs (15000)
                                                 .withStatusCode (&status));
        return stream != nullptr ? JSON::parse (stream->readEntireStreamAsString()) : var();
    }

    youtube::Results explain (const var& reply, int status)
    {
        if (status == 0)
            return { {}, "Couldn't reach YouTube. Check your internet connection." };

        // Google names the reason in one of two places, depending on the problem.
        auto error = reply["error"];
        StringArray reasons;
        for (auto* part : { "errors", "details" })
            if (auto* all = error[part].getArray())
                for (auto& e : *all)
                    reasons.add (e["reason"].toString());

        auto has = [&] (const char* r) { return reasons.contains (r, true); };
        if (has ("quotaExceeded") || has ("dailyLimitExceeded") || has ("rateLimitExceeded") || has ("RATE_LIMIT_EXCEEDED"))
            return { {}, "You've used up today's free YouTube searches. They start again at midnight Pacific time." };
        if (has ("accessNotConfigured") || has ("SERVICE_DISABLED"))
            return { {}, "YouTube search isn't turned on for this key yet. Click Key, then do step 1. It can take a few minutes to start working." };
        if (has ("keyInvalid") || has ("API_KEY_INVALID"))
            return { {}, "Google didn't accept this key. Copy it again and paste it here.", true };
        if (has ("API_KEY_SERVICE_BLOCKED") || has ("ipRefererBlocked") || has ("API_KEY_HTTP_REFERRER_BLOCKED") || has ("API_KEY_IP_ADDRESS_BLOCKED"))
            return { {}, "This key isn't allowed to search YouTube. In its settings on Google, allow YouTube Data API v3 and set application restrictions to None." };
        auto said = error["message"].toString();
        return { {}, "YouTube search didn't work (" + (said.isNotEmpty() ? said : "error " + String (status)) + ")." };
    }
}

String youtube::readLength (const String& iso)
{
    // Like PT1H2M3S. Live streams say P0D.
    int total = 0, number = 0;
    for (auto c : iso)
    {
        if (CharacterFunctions::isDigit (c))  { number = number * 10 + (int) (c - '0'); continue; }
        if (c == 'D') total += number * 86400;
        if (c == 'H') total += number * 3600;
        if (c == 'M') total += number * 60;
        if (c == 'S') total += number;
        number = 0;
    }
    if (total == 0)
        return {};
    auto two = [] (int n) { return String (n).paddedLeft ('0', 2); };
    return total >= 3600 ? String (total / 3600) + ":" + two (total / 60 % 60) + ":" + two (total % 60)
                         : String (total / 60) + ":" + two (total % 60);
}

youtube::Results youtube::search (const String& words, const String& key, const String& server)
{
    int status = 0;
    auto found = ask (URL (server + "/youtube/v3/search").withParameter ("part", "snippet").withParameter ("type", "video")
                          .withParameter ("videoEmbeddable", "true").withParameter ("videoSyndicated", "true")
                          .withParameter ("maxResults", "25").withParameter ("q", words), key, status);
    auto* items = found["items"].getArray();
    if (status != 200 || items == nullptr)
        return explain (found, status);

    Results r;
    StringArray ids;
    for (auto& i : *items)
    {
        auto id = i["id"]["videoId"].toString();
        if (id.isEmpty() || ! id.containsOnly (idCharacters))
            continue;
        auto s = i["snippet"];
        r.videos.push_back ({ id, plainText (s["title"].toString()), plainText (s["channelTitle"].toString()), {}, s["thumbnails"]["medium"]["url"].toString() });
        ids.add (id);
    }

    // Lengths come from a second, much cheaper request. The list is still useful without them.
    if (! ids.isEmpty())
    {
        auto details = ask (URL (server + "/youtube/v3/videos").withParameter ("part", "contentDetails").withParameter ("id", ids.joinIntoString (",")), key, status);
        if (auto* all = details["items"].getArray())
            for (auto& d : *all)
                for (auto& v : r.videos)
                    if (v.id == d["id"].toString())
                        v.length = readLength (d["contentDetails"]["duration"].toString());
    }
    return r;
}

//==============================================================================
#if JUCE_WEB_BROWSER
struct YouTubePanel::Player : WebBrowserComponent
{
    static Options options (const File& folder)
    {
        return Options().withBackend (Options::Backend::webview2)
                        .withWinWebView2Options (Options::WinWebView2().withUserDataFolder (folder).withStatusBarDisabled().withBackgroundColour (Colours::black))
                        .withResourceProvider ([] (const String& path) { return pageFor (path.substring (1)); });
    }
    explicit Player (const File& folder) : WebBrowserComponent (options (folder)) {}

    void show (const String& id)    { goToURL (getResourceProviderRoot() + id); }

    /** YouTube's player has to sit inside a page. Opened directly it fails with error 153, because it can't tell which app is asking. */
    static std::optional<Resource> pageFor (const String& id)
    {
        if (! id.containsOnly (idCharacters))
            return {};
        auto html = String (R"(<!doctype html><meta charset="utf-8"><meta name="referrer" content="strict-origin-when-cross-origin"><title>YouTube</title>
<style>html,body,iframe{margin:0;width:100%;height:100%;border:0;display:block;background:#000;overflow:hidden}</style>
<iframe title="YouTube video player" allow="autoplay; encrypted-media; picture-in-picture; fullscreen" allowfullscreen
 src="https://www.youtube.com/embed/VIDEO?autoplay=1&enablejsapi=1&origin=https://juce.backend&widget_referrer=https://app.zeb00m"></iframe>)").replace ("VIDEO", id);
        auto* bytes = reinterpret_cast<const std::byte*> (html.toRawUTF8());
        return Resource { { bytes, bytes + html.getNumBytesAsUTF8() }, "text/html" };
    }

    // Only the player itself loads here. Everything else, like its "Watch on YouTube" link, opens in the normal browser.
    bool pageAboutToLoad (const String& url) override
    {
        if (url.startsWith (getResourceProviderRoot()) || url.startsWith ("about:"))
            return true;
        newWindowAttemptingToLoad (url);
        return false;
    }
    void newWindowAttemptingToLoad (const String& url) override
    {
        if (url.startsWith ("https://"))
            URL (url).launchInDefaultBrowser();
    }
};
#else
struct YouTubePanel::Player : Component {};
#endif

//==============================================================================
struct YouTubePanel::Row : Component
{
    Row (YouTubePanel& p, youtube::Video v) : panel (p), video (std::move (v))
    {
        setTitle ("Play " + video.title);
        setMouseCursor (MouseCursor::PointingHandCursor);
    }
    std::unique_ptr<AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<AccessibilityHandler> (*this, AccessibilityRole::button, AccessibilityActions().addAction (AccessibilityActionType::press, [this] { panel.preview (video); }));
    }
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().withTrimmedBottom (6);
        if (isMouseOver() || panel.playing.id == video.id)
        {
            g.setColour (look::raised);
            g.fillRoundedRectangle (r.toFloat(), 7.0f);
        }
        r.reduce (6, 6);
        auto thumb = r.removeFromLeft (128).withHeight (72);
        g.setColour (Colours::black);
        g.fillRect (thumb);
        g.drawImage (picture, thumb.toFloat(), RectanglePlacement::centred);
        r.removeFromLeft (10);
        g.setColour (look::text);
        g.setFont (look::font (13.5f, true));
        g.drawFittedText (video.title, r.removeFromTop (36), Justification::topLeft, 2, 1.0f);
        g.setColour (look::quiet);
        g.setFont (look::font (12.5f));
        g.drawText (video.channel, r.removeFromTop (18), Justification::centredLeft, true);
        g.drawText (video.length, r.removeFromTop (18), Justification::centredLeft, true);
    }
    void mouseEnter (const MouseEvent&) override    { repaint(); }
    void mouseExit (const MouseEvent&) override     { repaint(); }
    void mouseUp (const MouseEvent& e) override     { if (e.mouseWasClicked()) panel.preview (video); }

    YouTubePanel& panel;
    const youtube::Video video;
    Image picture;
    JUCE_DECLARE_WEAK_REFERENCEABLE (Row)
};

//==============================================================================
YouTubePanel::YouTubePanel (PropertiesFile& p)
    : settings (p),
      terms ("YouTube Terms of Service", URL ("https://www.youtube.com/t/terms")),
      googlePrivacy ("Google Privacy Policy", URL ("https://policies.google.com/privacy")),
      privacy ("Zeb00m privacy", URL ("https://github.com/EvanLindsay0/Zeb00m/blob/main/docs/PRIVACY.md"))
{
    for (auto* c : std::initializer_list<Component*> { &close, &changeKey, &go, &words, &message, &view, &terms, &googlePrivacy, &privacy })
        addAndMakeVisible (c);
    for (auto* c : std::initializer_list<Component*> { &stop, &nowPlaying, &steps, &enableApi, &enableHelp, &makeKey, &makeHelp, &pasteHelp, &key, &saveKey })
        addChildComponent (c);
    for (auto* b : std::initializer_list<Button*> { &close, &changeKey, &go, &stop, &enableApi, &makeKey, &saveKey, &terms, &googlePrivacy, &privacy })
        b->setWantsKeyboardFocus (false);
    for (auto* l : { &terms, &googlePrivacy, &privacy })
    {
        l->setFont (look::font (11.5f), false);
        l->setColour (HyperlinkButton::textColourId, look::quiet);
    }
    for (auto* l : { &message, &steps, &enableHelp, &makeHelp, &pasteHelp })
    {
        l->setFont (look::font (13.5f));
        l->setColour (Label::textColourId, look::quiet);
        l->setJustificationType (Justification::topLeft);
        l->setMinimumHorizontalScale (1.0f);
    }
    nowPlaying.setFont (look::font (13.5f, true));
    nowPlaying.setMinimumHorizontalScale (1.0f);
    look::makePrimary (go);
    look::makePrimary (saveKey);

    for (auto* e : { &words, &key })
    {
        e->setFont (look::font (15.0f));
        e->setJustification (Justification::centredLeft);
    }
    words.setTitle ("Search YouTube");
    words.setTextToShowWhenEmpty ("Song or artist", look::quiet);
    key.setTitle ("Google API key");
    key.setPasswordCharacter ((juce_wchar) 0x2022);
    steps.setText ("Searching YouTube needs a free key from your Google account. You only do this once.\n\n"
                   "The key stays in Zeb00m's settings on this PC. By saving it you agree to the YouTube Terms of Service, and to the two privacy policies linked below.",
                   dontSendNotification);

    enableHelp.setText ("Sign in, make a project if Google asks for one, then click Enable.", dontSendNotification);
    makeHelp.setText ("Click Create credentials, then API key. Where it asks which APIs to allow, pick YouTube Data API v3. Copy the key it shows.", dontSendNotification);
    pasteHelp.setText ("3. Paste the key here", dontSendNotification);
    pasteHelp.setColour (Label::textColourId, look::text);

    view.setViewedComponent (&list, false);
    view.setScrollBarsShown (true, false);

    go.onClick = [this] { search (words.getText()); };
    words.onReturnKey = go.onClick;
    close.onClick = [this] { stopPreview(); if (onClose) onClose(); };
    words.onEscapeKey = key.onEscapeKey = close.onClick;
    stop.onClick = [this] { stopPreview(); };
    changeKey.onClick = [this] { showSetup (! settingUp); };
    enableApi.onClick = [] { URL ("https://console.cloud.google.com/apis/library/youtube.googleapis.com").launchInDefaultBrowser(); };
    makeKey.onClick = [] { URL ("https://console.cloud.google.com/apis/credentials").launchInDefaultBrowser(); };
    saveKey.onClick = [this]
    {
        auto k = key.getText().removeCharacters (" \t\r\n");
        if (k.isEmpty())
            return say ("Paste the key first.");
        settings.setValue ("youtubeKey", k);
        settings.saveIfNeeded();
        key.clear();
        showSetup (false);
        say ("Key saved. Search for a song.");
        focusInput();
    };
    key.onReturnKey = saveKey.onClick;
    view.setWantsKeyboardFocus (false);

    say ("Click a result to play it here.");
    showSetup (settings.getValue ("youtubeKey").isEmpty());
}

YouTubePanel::~YouTubePanel()
{
    stopTimer();
    searcher.removeAllJobs (true, 35000);
    pictures.removeAllJobs (true, 35000);
}

void YouTubePanel::say (const String& s)    { message.setText (s, dontSendNotification); }

void YouTubePanel::focusInput()
{
    if (isShowing())
        (settingUp ? key : words).grabKeyboardFocus();
}

void YouTubePanel::showSetup (bool on)
{
    if (on)
        stopPreview();
    settingUp = on;
    for (auto* c : std::initializer_list<Component*> { &steps, &enableApi, &enableHelp, &makeKey, &makeHelp, &pasteHelp, &key, &saveKey })
        c->setVisible (on);
    for (auto* c : std::initializer_list<Component*> { &words, &go, &view })
        c->setVisible (! on);
    const bool haveKey = settings.getValue ("youtubeKey").isNotEmpty();
    changeKey.setVisible (haveKey);
    changeKey.setButtonText (on ? "Back" : "Key");
    if (on)
        say ({});
    resized();
}

void YouTubePanel::search (const String& text)
{
    auto q = text.trim();
    auto k = settings.getValue ("youtubeKey");
    if (k.isEmpty())
        return showSetup (true);
    if (q.isEmpty() || searching)
        return;
    words.setText (q, false);
    searching = true;
    go.setEnabled (false);
    say ("Searching YouTube...");
    searcher.addJob ([weak = WeakReference<YouTubePanel> (this), q, k, where = server]
    {
        auto r = youtube::search (q, k, where);
        MessageManager::callAsync ([weak, r] { if (weak != nullptr) weak->showResults (r); });
    });
}

void YouTubePanel::showResults (youtube::Results r)
{
    searching = false;
    go.setEnabled (true);
    if (r.error.isNotEmpty())
    {
        if (r.badKey)
            showSetup (true);
        return say (r.error);
    }

    results = std::move (r.videos);
    say (results.empty() ? "YouTube found nothing for that. Try other words." : "Results from YouTube. Click one to play it here.");
    pictures.removeAllJobs (false, 0);
    rows.clear();
    for (auto& v : results)
    {
        auto* row = rows.add (new Row (*this, v));
        list.addAndMakeVisible (row);
        if (v.thumbnail.startsWith ("https://"))
            pictures.addJob ([weak = WeakReference<Row> (row), url = URL (v.thumbnail)]
            {
                MemoryBlock data;
                if (auto in = url.createInputStream (URL::InputStreamOptions (URL::ParameterHandling::inAddress).withConnectionTimeoutMs (10000)))
                    in->readIntoMemoryBlock (data, 2000000);
                auto image = ImageFileFormat::loadFrom (data.getData(), data.getSize());
                MessageManager::callAsync ([weak, image] { if (weak != nullptr) { weak->picture = image; weak->repaint(); } });
            });
    }
    resized();
    view.setViewPosition (0, 0);
}

void YouTubePanel::openInBrowser (const youtube::Video& v)
{
    URL ("https://www.youtube.com/watch?v=" + v.id).launchInDefaultBrowser();
}

void YouTubePanel::preview (const youtube::Video& v)
{
   #if JUCE_WEB_BROWSER
    if (player == nullptr)
    {
        auto folder = settings.getFile().getSiblingFile ("YouTube player");
        if (WebBrowserComponent::areOptionsSupported (Player::options (folder)))
        {
            player = std::make_unique<Player> (folder);
            addChildComponent (*player);
        }
    }
   #endif
    if (player == nullptr)
    {
        say ("Playing here needs Microsoft Edge WebView2, so this opens in your browser.");
        return openInBrowser (v);
    }

    playing = v;
    if (onPreview) onPreview();
    nowPlaying.setText (v.title, dontSendNotification);
    resized(); // YouTube only allows playing once its player is on screen and big enough
    for (auto* c : std::initializer_list<Component*> { player.get(), &nowPlaying, &stop })
        c->setVisible (true);
   #if JUCE_WEB_BROWSER
    player->show (v.id);
   #endif
    list.repaint();
    for (auto* r : rows) r->repaint();
    startTimerHz (2);
}

void YouTubePanel::stopPreview()
{
    stopTimer();
    if (! isPreviewing())
        return;
    playing = {};
    player.reset(); // closing the page for good is the sure way to silence it
    for (auto* c : std::initializer_list<Component*> { &nowPlaying, &stop })
        c->setVisible (false);
    for (auto* r : rows) r->repaint();
    resized();
}

void YouTubePanel::timerCallback()
{
    // YouTube doesn't allow its videos to play from a window nobody can see.
    if (auto* peer = getPeer(); peer == nullptr || peer->isMinimised())
        stopPreview();
}

void YouTubePanel::askPlayer (const String& script, std::function<void (String)> done)
{
   #if JUCE_WEB_BROWSER
    if (player != nullptr)
        player->evaluateJavascript (script, [done] (WebBrowserComponent::EvaluationResult r) { done (r.getResult() != nullptr ? r.getResult()->toString() : String()); });
   #else
    ignoreUnused (script, done);
   #endif
}

void YouTubePanel::paint (Graphics& g)
{
    g.fillAll (look::panel);
    g.setColour (look::line);
    g.fillRect (0, 0, 1, getHeight());
    g.setColour (look::text);
    g.setFont (look::font (15.5f, true));
    g.drawText ("YouTube", 16, 10, 120, 26, Justification::centredLeft);
}

void YouTubePanel::resized()
{
    auto r = getLocalBounds().withTrimmedLeft (1).reduced (12, 0);
    auto top = r.removeFromTop (46).withSizeKeepingCentre (r.getWidth(), 28);
    close.setBounds (top.removeFromRight (62));
    top.removeFromRight (6);
    changeKey.setBounds (top.removeFromRight (54));

    auto links = r.removeFromBottom (26);
    terms.setBounds (links.removeFromLeft (links.getWidth() * 2 / 5));
    googlePrivacy.setBounds (links.removeFromLeft (links.getWidth() * 3 / 5));
    privacy.setBounds (links);

    if (settingUp)
    {
        for (auto [c, h] : { std::pair<Component*, int> { &steps, 104 }, { &enableApi, 36 }, { &enableHelp, 46 }, { &makeKey, 36 }, { &makeHelp, 62 },
                             { &pasteHelp, 26 }, { &key, 36 }, { &saveKey, 44 }, { &message, 80 } })
            c->setBounds (r.removeFromTop (h));
        saveKey.setBounds (saveKey.getBounds().withTrimmedTop (8));
        return;
    }

    auto line = r.removeFromTop (34);
    go.setBounds (line.removeFromRight (76));
    line.removeFromRight (6);
    words.setBounds (line);
    r.removeFromTop (8);

    if (isPreviewing())
    {
        player->setBounds (r.removeFromTop (jmax (200, r.getWidth() * 9 / 16)));
        auto under = r.removeFromTop (40).withTrimmedTop (6).withTrimmedBottom (6);
        stop.setBounds (under.removeFromRight (54));
        nowPlaying.setBounds (under);
    }

    message.setBounds (r.removeFromTop (results.empty() ? 80 : 44));
    view.setBounds (r);
    auto w = view.getWidth() - view.getScrollBarThickness();
    list.setSize (w, jmax (1, rows.size() * 90));
    for (int i = 0; i < rows.size(); ++i)
        rows[i]->setBounds (0, i * 90, w, 90);
}
