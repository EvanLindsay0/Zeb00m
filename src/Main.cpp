#include "MainComponent.h"
#include "SelfTest.h"
#include "Matching.h"
#include "TitleBar.h"
#include <iostream>
#if JUCE_WINDOWS
 #define NOMINMAX
 #define WIN32_LEAN_AND_MEAN
 #include <windows.h>
#endif

using namespace juce;

class Zeb00mApp : public JUCEApplication
{
public:
    const String getApplicationName() override      { return "Zeb00m"; }
    const String getApplicationVersion() override   { return ProjectInfo::versionString; }
    bool moreThanOneInstanceAllowed() override      { return getCommandLineParameters().contains ("--selftest") || getCommandLineParameters().contains ("--analyse"); }

    void initialise (const String&) override
    {
        auto args = getCommandLineParameterArray();
        if (args.contains ("--selftest"))
        {
            MessageManager::callAsync ([this, args] { setApplicationReturnValue (runSelfTest (args)); quit(); });
            return;
        }

        if (args.contains ("--analyse")) // prints what the app hears in some WAV files, for checking accuracy
        {
            for (auto& a : args)
                if (a.endsWithIgnoreCase (".wav"))
                {
                    auto i = SongInfo::analyse (File::getCurrentWorkingDirectory().getChildFile (a));
                    std::cout << File (a).getFileName() << "\t" << i.bpm << "\t" << i.firstBar << "\t" << (i.steady ? "steady" : "varies")
                              << "\t" << SongInfo::keyName (i.key) << "\t" << (i.keyIsClear ? "clear" : "unclear") << std::endl;
                }
            return quit();
        }

       #if JUCE_WINDOWS
        CreateMutexW (nullptr, FALSE, L"Zeb00mIsOpen"); // the installer looks for this. Windows lets go of it when the app ends
       #endif
        LookAndFeel::setDefaultLookAndFeel (&style);
        PropertiesFile::Options o;
        o.applicationName = "Zeb00m";
        o.filenameSuffix = "settings";
        o.folderName = "Zeb00m";
        o.osxLibrarySubFolder = "Application Support";
        properties.setStorageParameters (o);
        window = std::make_unique<Window> (*this, *properties.getUserSettings());
        openFromCommandLine (args);
    }

    void shutdown() override
    {
        window.reset();
        LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

    void systemRequestedQuit() override
    {
        if (window == nullptr)
            return quit();
        window->main().saveIfNeededThen ([] { JUCEApplication::quit(); });
    }

    void anotherInstanceStarted (const String& commandLine) override    { openFromCommandLine (StringArray::fromTokens (commandLine, true)); }

private:
    void openFromCommandLine (const StringArray& args)
    {
        for (auto& a : args)
            if (a.unquoted().endsWithIgnoreCase (".zeb"))
                window->main().saveIfNeededThen ([this, f = File::getCurrentWorkingDirectory().getChildFile (a.unquoted())] { window->main().openProject (f); });
    }

    struct Window : DocumentWindow
    {
        Window (Zeb00mApp& a, PropertiesFile& p) : DocumentWindow ("Zeb00m", look::panel, allButtons), app (a), settings (p)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new MainComponent (p), true);
            main().onTitleChange = [this] { setName (main().getTitle()); };
            setName (main().getTitle());
            setResizable (true, false);
            setResizeLimits (1120, 620, 10000, 10000);
            if (! restoreWindowStateFromString (p.getValue ("window")))
                centreWithSize (getWidth(), getHeight());
            matchTitleBar (*this);
            setVisible (true);
            main().grabKeyboardFocus();
        }
        ~Window() override                  { settings.setValue ("window", getWindowStateAsString()); }
        void closeButtonPressed() override  { app.systemRequestedQuit(); }
        MainComponent& main()               { return *dynamic_cast<MainComponent*> (getContentComponent()); }
        Zeb00mApp& app;
        PropertiesFile& settings;
    };

    look::Style style;
    ApplicationProperties properties;
    std::unique_ptr<Window> window;
};

START_JUCE_APPLICATION (Zeb00mApp)
