#include "StartPanel.h"

StartPanel::StartPanel (juce::AudioDeviceManager& d, const juce::Array<juce::File>& recent, bool showsAtStart)  : devices (d)
{
    const std::pair<const char*, const char*> texts[] {
        { "Vocals auf Beat aufnehmen...", "Beat importieren, Tempo erkennen, Vocal-Spur aufnahmebereit" },
        { "Vocals ohne Beat aufnehmen", "Aufnahme ohne Metronom, Tempo wird aus den Vocals ermittelt" },
        { "Beat erstellen", "Neues Projekt mit Drum-Spur" },
        { "Projekt öffnen...", "" } };

    for (size_t i = 0; i < ways.size(); ++i)
    {
        ways[i].setButtonText (utf8 (texts[i].first));
        ways[i].setTooltip (utf8 (texts[i].second));
        ways[i].onClick = [this, i] { if (onWay) onWay ((Way) i); };
        addAndMakeVisible (ways[i]);
    }

    for (const auto& file : recent)
    {
        auto& button = *projects.emplace_back (std::make_unique<juce::TextButton> (file.getFileNameWithoutExtension()));
        button.setTooltip (file.getFullPathName());
        button.onClick = [this, file] { if (onOpen) onOpen (file); };
        addAndMakeVisible (button);

        if (projects.size() == 4)
            break;
    }

    input.setTextWhenNothingSelected (utf8 ("Mikrofon wählen"));
    input.setTextWhenNoChoicesAvailable ("Kein Mikrofon gefunden");
    input.onChange = [this] { chooseInput(); };
    device.setButtonText (utf8 ("Audiogerät..."));
    device.onClick = [this] { if (onDevice) onDevice(); };
    always.setButtonText ("Beim Start zeigen");
    always.setToggleState (showsAtStart, juce::dontSendNotification);
    always.onClick = [this] { if (onShowsAtStart) onShowsAtStart (always.getToggleState()); };
    problem.setColour (juce::Label::textColourId, Colours::dim);
    problem.setJustificationType (juce::Justification::topLeft);

    for (auto* component : std::initializer_list<juce::Component*> { &input, &device, &always, &problem })
        addAndMakeVisible (component);

    devices.addChangeListener (this);
    setSize (720, 400);
    refresh();
}

StartPanel::~StartPanel()       { devices.removeChangeListener (this); }

bool StartPanel::hasInput() const
{
    const auto* current = devices.getCurrentAudioDevice();
    return current != nullptr && ! current->getActiveInputChannels().isZero();
}

void StartPanel::refresh()
{
    auto* type = devices.getCurrentDeviceTypeObject();
    inputNames = type != nullptr ? type->getDeviceNames (true) : juce::StringArray();
    input.clear (juce::dontSendNotification);
    input.addItemList (inputNames, 1);

    if (hasInput())
        input.setSelectedId (inputNames.indexOf (devices.getAudioDeviceSetup().inputDeviceName) + 1, juce::dontSendNotification);

    problem.setText ({}, juce::dontSendNotification);
    check.reset();
    repaint();
}

void StartPanel::chooseInput()
{
    if (! juce::isPositiveAndBelow (input.getSelectedId() - 1, inputNames.size()))
        return;

    auto setup = devices.getAudioDeviceSetup();
    setup.inputDeviceName = inputNames[input.getSelectedId() - 1];
    setup.useDefaultInputChannels = true;

    if (auto* type = devices.getCurrentDeviceTypeObject(); type != nullptr && ! type->hasSeparateInputsAndOutputs())
        setup.outputDeviceName = setup.inputDeviceName;

    const auto error = devices.setAudioDeviceSetup (setup, true);
    refresh();

    if (error.isNotEmpty())
        problem.setText (utf8 ("Audiogerät konnte nicht geöffnet werden: ") + error, juce::dontSendNotification);
}

juce::String StartPanel::describe (InputCheck::State state)
{
    using State = InputCheck::State;

    switch (state)
    {
        case State::noInput:    return utf8 ("Kein Eingang aktiv. Bitte ein Mikrofon auswählen.");
        case State::dead:       return utf8 ("Kein Eingangssignal. Stummschaltung prüfen und unter Windows-Einstellungen, Datenschutz, Mikrofon den Zugriff für Desktop-Apps erlauben.");
        case State::waiting:    return utf8 ("Pegeltest: einige Zeilen in Aufnahmelautstärke einsprechen.");
        case State::tooSoft:    return utf8 ("Pegel zu niedrig. Eingangsverstärkung erhöhen oder Mikrofonabstand verringern.");
        case State::good:       return utf8 ("Pegel in Ordnung.");
        case State::close:      return utf8 ("Pegel hoch. Eingangsverstärkung leicht reduzieren.");
        case State::clipping:   return utf8 ("Eingang übersteuert. Eingangsverstärkung reduzieren.");
        default:                return {};
    }
}

void StartPanel::update (float peak)
{
    check.add (peak, juce::Time::getMillisecondCounterHiRes() * 0.001);
    meter.update (peak, peak);
    repaint (meterArea);

    if (const auto next = check.getState (hasInput()); std::exchange (state, next) != next)
        repaint (verdictArea);
}

void StartPanel::resized()
{
    auto area = getLocalBounds().reduced (18);
    always.setBounds (area.removeFromBottom (24).removeFromLeft (200));
    area.removeFromBottom (10);
    left = area.removeFromLeft (area.getWidth() / 2 - 12);
    right = area.withTrimmedLeft (24);

    auto column = left.withTrimmedTop (30);

    for (auto& way : ways)
    {
        way.setBounds (column.removeFromTop (40));
        column.removeFromTop (8);
    }

    for (auto& project : projects)
    {
        project->setBounds (column.removeFromTop (24).withTrimmedLeft (16));
        column.removeFromTop (4);
    }

    column = right.withTrimmedTop (30);
    input.setBounds (column.removeFromTop (30));
    column.removeFromTop (14);
    meterArea = column.removeFromTop (18);
    column.removeFromTop (12);
    verdictArea = column.removeFromTop (84);
    device.setBounds (column.removeFromBottom (28).removeFromLeft (130));
    problem.setBounds (column);
}

void StartPanel::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    g.drawText (utf8 ("Neues Projekt"), left.withHeight (24), juce::Justification::centredLeft);
    g.drawText ("Mikrofon", right.withHeight (24), juce::Justification::centredLeft);
    g.setColour (Colours::line);
    g.fillRect (right.getX() - 12, right.getY(), 1, right.getHeight());
    meter.paint (g, meterArea);
    g.setColour (state == InputCheck::State::clipping ? Colours::red : Colours::text);
    g.setFont (juce::FontOptions (15.0f));
    g.drawFittedText (describe (state), verdictArea, juce::Justification::topLeft, 4, 1.0f);
}
