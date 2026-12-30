#include "BuiltInPlugins.h"
#include "PluginCheck.h"
#include "ui/MainComponent.h"
#include "ui/WindowLook.h"
#include <cmath>

class DawApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override       { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override    { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override             { return true; }

    void initialise (const juce::String& commandLine) override
    {
        if (const auto args = getCommandLineParameterArray(); args.size() >= 2 && args[0] == "--render-previews")
        {
            juce::LookAndFeel::setDefaultLookAndFeel (&look);
            previewRunner = std::make_unique<PreviewRunner> (juce::File (args[1]), [] { quit(); });
            return;
        }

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
        previewRunner.reset();
        check.reset();
        window.reset();
        settings.reset();
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

private:
    struct PreviewRunner final : private juce::Timer
    {
        struct Job
        {
            juce::String key, fileName;
            int width = 0, height = 0;
            std::function<void (juce::AudioProcessor&)> tweak;
        };

        PreviewRunner (juce::File dir, std::function<void()> onDone)
            : outDir (std::move (dir)), done (std::move (onDone))
        {
            outDir.createDirectory();
            jobs = {
                { "vok4lz", "v0k4lz.png",         1454, 898, {} },
                { "master", "master-channel.png", 1052, 740, {} },
                { "fet",    "bummble-g.png",      1000, 600, [] (juce::AudioProcessor& p)
                {
                    for (auto* param : p.getParameters())
                        if (param->getName (64).equalsIgnoreCase ("Threshold"))
                            param->setValueNotifyingHost (0.55f);
                } },
                { "irig",   "microshyne.png",     0, 0, {} },
                { "eq",     "as1-7band-eq.png",   900, 520, [] (juce::AudioProcessor& p)
                {
                    for (auto* param : p.getParameters())
                    {
                        const auto name = param->getName (64);
                        if (name.containsIgnoreCase ("1 dB")) param->setValueNotifyingHost (0.58f);
                        else if (name.containsIgnoreCase ("3 dB")) param->setValueNotifyingHost (0.42f);
                        else if (name.containsIgnoreCase ("5 dB")) param->setValueNotifyingHost (0.60f);
                    }
                } }
            };
            startNext();
        }

        ~PreviewRunner() override
        {
            stopTimer();
            editor.reset();
            processor.reset();
            mainComp.reset();
            tempSettings.reset();
            if (tempSettingsFile.existsAsFile())
                tempSettingsFile.deleteFile();
        }

    private:
        void savePng (const juce::Image& image, const juce::String& fileName) const
        {
            if (! image.isValid())
                return;
            const auto file = outDir.getChildFile (fileName);
            file.deleteFile();
            if (juce::FileOutputStream out (file); out.openedOk())
                juce::PNGImageFormat().writeImageToStream (image, out);
        }

        void startNext()
        {
            waitingForSnapshot = false;
            if (step == 0)
            {
                tempSettingsFile = juce::File::getSpecialLocation (juce::File::tempDirectory)
                    .getChildFile ("as1_preview_" + juce::Uuid().toString() + ".settings");
                juce::PropertiesFile::Options tempOptions;
                tempOptions.applicationName = "AS1Preview";
                tempOptions.filenameSuffix = ".settings";
                tempSettings = std::make_unique<juce::PropertiesFile> (tempSettingsFile, tempOptions);
                mainComp = std::make_unique<MainComponent> (*tempSettings);
                mainComp->setSize (1680, 960);
                mainComp->setVisible (true);
                mainComp->populatePreviewDemo();
                mainComp->resized();
                waitingForSnapshot = true;
                startTimer (350);
                return;
            }

            const int jobIndex = step - 1;
            if (jobIndex >= (int) jobs.size())
            {
                if (done)
                    done();
                return;
            }

            const auto& job = jobs[(size_t) jobIndex];
            processor = createBuiltInPlugin (job.key);
            if (processor == nullptr)
            {
                ++step;
                startTimer (10);
                return;
            }

            constexpr double rate = 48000.0;
            constexpr int blockSize = 256;
            processor->prepareToPlay (rate, blockSize);
            if (job.tweak)
                job.tweak (*processor);

            juce::AudioBuffer<float> buffer (juce::jmax (2, processor->getTotalNumInputChannels(), processor->getTotalNumOutputChannels()), blockSize);
            juce::MidiBuffer midi;
            juce::Random random (42);
            constexpr int totalSamples = (int) (1.5 * rate);
            for (int pos = 0; pos < totalSamples; pos += blockSize)
            {
                buffer.clear();
                for (int i = 0; i < blockSize; ++i)
                {
                    const double t = (double) (pos + i) / rate;
                    const double beat = std::fmod (t, 0.5);
                    const double kick = 0.42 * std::exp (-beat * 10.0) * std::sin (juce::MathConstants<double>::twoPi * 62.0 * beat);
                    const double pad = 0.16 * std::sin (juce::MathConstants<double>::twoPi * 220.0 * t)
                                     + 0.12 * std::sin (juce::MathConstants<double>::twoPi * 329.63 * t)
                                     + 0.08 * std::sin (juce::MathConstants<double>::twoPi * 440.0 * t)
                                     + 0.06 * std::sin (juce::MathConstants<double>::twoPi * 1240.0 * t);
                    const double hat = beat < 0.08 ? (random.nextDouble() - 0.5) * 0.22 : (random.nextDouble() - 0.5) * 0.03;
                    const float l = (float) juce::jlimit (-0.75, 0.75, kick + pad + hat);
                    const float r = (float) juce::jlimit (-0.75, 0.75, kick + pad * 0.94 - hat * 0.8);
                    if (buffer.getNumChannels() > 0) buffer.setSample (0, i, l);
                    if (buffer.getNumChannels() > 1) buffer.setSample (1, i, r);
                }
                midi.clear();
                processor->processBlock (buffer, midi);
            }

            editor.reset (processor->createEditorAndMakeActive());
            if (editor != nullptr)
            {
                if (job.width > 0 && job.height > 0)
                    editor->setSize (job.width, job.height);
                editor->setVisible (true);
            }
            waitingForSnapshot = true;
            startTimer (300);
        }

        void timerCallback() override
        {
            stopTimer();
            if (waitingForSnapshot)
            {
                if (step == 0 && mainComp != nullptr)
                {
                    savePng (mainComp->createComponentSnapshot (mainComp->getLocalBounds()), "as1-pac.png");
                    mainComp.reset();
                    tempSettings.reset();
                    if (tempSettingsFile.existsAsFile())
                        tempSettingsFile.deleteFile();
                }
                else if (step >= 1 && step - 1 < (int) jobs.size())
                {
                    if (editor != nullptr)
                        savePng (editor->createComponentSnapshot (editor->getLocalBounds()), jobs[(size_t) (step - 1)].fileName);
                    editor.reset();
                    if (processor != nullptr)
                    {
                        processor->releaseResources();
                        processor.reset();
                    }
                }
                ++step;
            }
            startNext();
        }

        juce::File outDir, tempSettingsFile;
        std::function<void()> done;
        std::vector<Job> jobs;
        int step = 0;
        bool waitingForSnapshot = false;
        std::unique_ptr<juce::PropertiesFile> tempSettings;
        std::unique_ptr<MainComponent> mainComp;
        std::unique_ptr<juce::AudioProcessor> processor;
        std::unique_ptr<juce::AudioProcessorEditor> editor;
    };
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
            setResizeLimits (1240, 400, 10000, 10000);
            getMain().getWindowManager().restoreMainWindow (*this, 1240, 400, getWidth(), getHeight());
            setVisible (true);
            WindowLook::darkenTitleBar (*this);
            getMain().grabKeyboardFocus();
        }

        ~Window() override
        {
            getMain().getWindowManager().saveMainWindow (*this);
            getMain().getWindowManager().save();
        }

        MainComponent& getMain()            { return *static_cast<MainComponent*> (getContentComponent()); }
        void closeButtonPressed() override  { getInstance()->systemRequestedQuit(); }

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Window)
    };

    WindowLook look;
    std::unique_ptr<PreviewRunner> previewRunner;
    std::unique_ptr<PluginCheck> check;
    std::unique_ptr<juce::PropertiesFile> settings;
    std::unique_ptr<Window> window;
};

START_JUCE_APPLICATION (DawApplication)
