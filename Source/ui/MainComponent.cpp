#include "MainComponent.h"

namespace
{
juce::String utf8 (const char* text)    { return juce::String::fromUTF8 (text); }

juce::String formatTime (double seconds)
{
    const auto ms = (juce::int64) (seconds * 1000.0);
    return juce::String::formatted ("%02d:%02d.%03d", (int) (ms / 60000), (int) (ms / 1000 % 60), (int) (ms % 1000));
}
}

MainComponent::MainComponent (juce::PropertiesFile& s)  : settings (s)
{
    openButton.setButtonText (utf8 ("Öffnen"));
    playButton.setButtonText ("Play");
    startButton.setButtonText ("Zum Anfang");
    deviceButton.setButtonText (utf8 ("Audiogerät"));

    openButton.onClick   = [this] { chooseFile(); };
    playButton.onClick   = [this] { togglePlay(); };
    startButton.onClick  = [this] { engine.seek (0.0); };
    deviceButton.onClick = [this] { showDeviceSettings(); };

    for (auto* button : { &openButton, &playButton, &startButton, &deviceButton })
    {
        button->setWantsKeyboardFocus (false); // the space bar belongs to play/stop
        addAndMakeVisible (button);
    }

    volume.setRange (-60.0, 6.0, 0.1);
    volume.setSkewFactorFromMidPoint (-12.0);
    volume.setDoubleClickReturnValue (true, 0.0);
    volume.setTextValueSuffix (" dB");
    volume.setTextBoxStyle (juce::Slider::TextBoxRight, false, 76, 24);
    volume.onValueChange = [this] { engine.setGain (juce::Decibels::decibelsToGain ((float) volume.getValue(), -60.0f)); };
    volume.setValue (0.0, juce::sendNotificationSync);

    volumeLabel.setText (utf8 ("Lautstärke"), juce::dontSendNotification);
    timeLabel.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 24.0f, juce::Font::plain));
    fileLabel.setMinimumHorizontalScale (1.0f);

    for (auto* component : std::initializer_list<juce::Component*> { &volume, &volumeLabel, &timeLabel, &fileLabel, &statusLabel, &waveform })
        addAndMakeVisible (component);

    setWantsKeyboardFocus (true);

    const auto savedDevice = settings.getXmlValue ("audioDevice");
    const auto error = devices.initialise (0, 2, savedDevice.get(), true);
    devices.addAudioCallback (&output);

    if (error.isNotEmpty())
        juce::Logger::writeToLog ("Audio device: " + error);

    setSize (960, 480);
    startTimerHz (30);
}

MainComponent::~MainComponent()
{
    stopTimer();
    saveDeviceSettings();
    devices.removeAudioCallback (&output);
    devices.closeAudioDevice();
}

void MainComponent::saveDeviceSettings()
{
    if (const auto xml = devices.createStateXml())
        settings.setValue ("audioDevice", xml.get());
}

void MainComponent::openFile (const juce::File& file)
{
    if (const auto result = engine.load (file); result.failed())
    {
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::WarningIcon)
                                          .withTitle ("Geht nicht")
                                          .withMessage (result.getErrorMessage())
                                          .withButton ("OK", 1)
                                          .withAssociatedComponent (this),
                                      nullptr);
        return;
    }

    fileLabel.setText (file.getFileName(), juce::dontSendNotification);
    settings.setValue ("lastFolder", file.getParentDirectory().getFullPathName());
    waveform.setFile (file);
}

void MainComponent::chooseFile()
{
    chooser = std::make_unique<juce::FileChooser> (utf8 ("Audiodatei öffnen"),
                                                   juce::File (settings.getValue ("lastFolder", juce::File::getSpecialLocation (juce::File::userMusicDirectory).getFullPathName())),
                                                   engine.getFormats().getWildcardForAllFormats());

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& c)
                          {
                              if (const auto file = c.getResult(); file != juce::File())
                                  openFile (file);
                          });
}

void MainComponent::togglePlay()
{
    if (engine.isPlaying())
        engine.stop();
    else
        engine.play();
}

void MainComponent::showDeviceSettings()
{
    auto selector = std::make_unique<juce::AudioDeviceSelectorComponent> (devices, 0, 0, 1, 2, false, false, true, false);
    selector->setSize (520, 360);

    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = utf8 ("Audiogerät");
    options.dialogBackgroundColour = getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId);
    options.content.setOwned (selector.release());
    options.componentToCentreAround = this;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.launchAsync();
}

juce::String MainComponent::describeDevice() const
{
    if (auto* device = devices.getCurrentAudioDevice())
    {
        const auto rate = device->getCurrentSampleRate();
        const auto block = device->getCurrentBufferSizeSamples();
        return device->getName() + "  |  " + juce::String (rate / 1000.0, 1).replaceCharacter ('.', ',') + " kHz  |  "
             + juce::String (block) + " Samples (" + juce::String (1000.0 * block / rate, 1).replaceCharacter ('.', ',') + " ms)"
             + "  |  Aussetzer: " + juce::String (engine.getUnderrunCount() + juce::jmax (0, devices.getXRunCount()));
    }

    return utf8 ("Kein Audiogerät offen. Klick auf Audiogerät und wähl eins aus.");
}

void MainComponent::timerCallback()
{
    const bool loaded = engine.isLoaded();
    playButton.setEnabled (loaded);
    startButton.setEnabled (loaded);
    playButton.setButtonText (engine.isPlaying() ? "Stopp" : "Play");
    timeLabel.setText (formatTime (engine.getPositionSeconds()) + " / " + formatTime (engine.getLengthSeconds()), juce::dontSendNotification);
    statusLabel.setText (describeDevice(), juce::dontSendNotification);
    waveform.updatePlayhead();

    for (int channel = 0; channel < 2; ++channel)
    {
        auto& level = meterLevels[(size_t) channel];
        level = juce::jmax (engine.readPeak (channel), level * 0.85f);
    }

    repaint (meterArea);
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId));

    auto area = meterArea;
    const int barHeight = area.getHeight() / 2 - 1;

    for (const auto level : meterLevels)
    {
        auto bar = area.removeFromTop (barHeight);
        area.removeFromTop (2);
        g.setColour (juce::Colour (0xff101214));
        g.fillRect (bar);

        const float dB = juce::Decibels::gainToDecibels (level, -60.0f);
        g.setColour (dB >= 0.0f ? juce::Colour (0xffe03a3a) : dB > -6.0f ? juce::Colour (0xffe0a03a) : juce::Colour (0xff5fae6a));
        g.fillRect (bar.withWidth (juce::roundToInt ((float) bar.getWidth() * juce::jlimit (0.0f, 1.0f, (dB + 60.0f) / 60.0f))));
    }
}

void MainComponent::resized()
{
    auto area = getLocalBounds().reduced (12);

    auto top = area.removeFromTop (36);
    openButton.setBounds (top.removeFromLeft (100));
    top.removeFromLeft (8);
    playButton.setBounds (top.removeFromLeft (100));
    top.removeFromLeft (8);
    startButton.setBounds (top.removeFromLeft (110));
    deviceButton.setBounds (top.removeFromRight (120));
    top.removeFromRight (12);
    timeLabel.setBounds (top.withTrimmedLeft (12));

    area.removeFromTop (8);
    fileLabel.setBounds (area.removeFromTop (24));

    statusLabel.setBounds (area.removeFromBottom (24));
    area.removeFromBottom (4);

    auto bottom = area.removeFromBottom (28);
    volumeLabel.setBounds (bottom.removeFromLeft (90));
    volume.setBounds (bottom.removeFromLeft (300));
    bottom.removeFromLeft (16);
    meterArea = bottom.withSizeKeepingCentre (bottom.getWidth(), 18);

    area.removeFromBottom (8);
    waveform.setBounds (area);
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::spaceKey)                                            { togglePlay(); return true; }
    if (key == juce::KeyPress::homeKey)                                             { engine.seek (0.0); return true; }
    if (key == juce::KeyPress ('o', juce::ModifierKeys::commandModifier, 0))        { chooseFile(); return true; }

    return false;
}

bool MainComponent::isInterestedInFileDrag (const juce::StringArray& files)
{
    return files.size() == 1;
}

void MainComponent::filesDropped (const juce::StringArray& files, int, int)
{
    openFile (juce::File (files[0]));
}
