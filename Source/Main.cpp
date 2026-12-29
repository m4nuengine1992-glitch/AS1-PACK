#include "PluginCheck.h"
#include "ui/MainComponent.h"
#include "ui/WindowLook.h"

class DawApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override       { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override    { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override             { return true; }

    void initialise (const juce::String& commandLine) override
    {
        if (PluginLibrary::handleCommandLine (getCommandLineParameterArray()))
        {
            quit();
            return;
        }

        if (check = PluginCheck::make (getCommandLineParameterArray(), [] { quit(); }); check != nullptr)
            return;

        juce::PropertiesFile::Options options;
        options.applicationName = "M4NU DAW";
        options.filenameSuffix = ".settings";
        options.folderName = "M4NU";
        options.osxLibrarySubFolder = "Application Support";
        settings = std::make_unique<juce::PropertiesFile> (options);
        juce::LookAndFeel::setDefaultLookAndFeel (&look);
        juce::Desktop::getInstance().setGlobalScaleFactor (MainComponent::getViewScale (*settings)); // before the first window
        window = std::make_unique<Window> (*settings);

        if (const auto path = commandLine.unquoted().trim(); juce::File::isAbsolutePath (path))
        {
            window->getMain().openFile (juce::File (path));
            window->getMain().offerBackup();
        }
        else
            window->getMain().offerBackup();
    }

    void systemRequestedQuit() override
    {
        if (window == nullptr)
        {
            quit();
            return;
        }

        window->getMain().whenSafeToLeave ([] { quit(); });
    }

    void shutdown() override
    {
        check.reset();
        window.reset();
        settings.reset();
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

private:
    struct Window final : public juce::DocumentWindow
    {
        explicit Window (juce::PropertiesFile& s)
            : DocumentWindow (juce::String ("AS1 PAC ") + (sizeof (void*) == 8 ? "(64 Bit)" : "(32 Bit)"),
                              juce::Desktop::getInstance().getDefaultLookAndFeel().findColour (ResizableWindow::backgroundColourId),
                              allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new MainComponent (s), true);
            setResizable (true, false);
            setResizeLimits (1100, 640, 10000, 10000);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
            WindowLook::darkenTitleBar (*this);
            getMain().grabKeyboardFocus();
        }

        MainComponent& getMain()            { return *static_cast<MainComponent*> (getContentComponent()); }
        void closeButtonPressed() override  { getInstance()->systemRequestedQuit(); }
        void resized() override
        {
            DocumentWindow::resized();

            if (auto* main = dynamic_cast<MainComponent*> (getContentComponent()))
                main->applyWindowScale();
        }

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Window)
    };

    WindowLook look;
    std::unique_ptr<PluginCheck> check;
    std::unique_ptr<juce::PropertiesFile> settings;
    std::unique_ptr<Window> window;
};

START_JUCE_APPLICATION (DawApplication)
