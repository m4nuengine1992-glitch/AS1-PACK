#pragma once

#include "TrackHeader.h"
#include "../engine/DeviceIO.h"
#include "../engine/InputCheck.h"
#include "../engine/LatencyTuner.h"

/** Everything to look at before a take: level, monitoring, latency, the room and the free space. */
class RecordPanel final : public juce::Component
{
public:
    /** roomFile: where the sound of the empty room is kept. */
    RecordPanel (Session&, PlaybackEngine&, DeviceIO&, juce::AudioDeviceManager&, juce::File roomFile);
    ~RecordPanel() override;

    std::function<juce::StringArray()> getInputNames;       // the active ones
    std::function<int()> getInput;                          // the one to test, counted among these
    std::function<LatencyCorrections::Correction()> getCorrection;
    std::function<void (LatencyCorrections::Correction)> onCorrection;
    std::function<void()> onDevice, onKeep, onMonitoring;
    std::function<bool()> isMonitoring, isDirect;           // direct: past the plugins
    std::function<void (bool)> onDirect;
    std::function<void()> onFilter;                         // the filter of the inputs is to be kept
    std::function<void()> onSwitched;                       // another mode or buffer is to be kept
    std::function<bool (const juce::KeyPress&)> onKey;

    /** Call regularly. inputPeak: the highest since the last call. */
    void update (float inputPeak);

    /** True while it opens one device setting after the other. */
    bool isTrying() const noexcept                          { return tuner.isRunning(); }

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override    { return onKey != nullptr && onKey (key); }
    void visibilityChanged() override                       { check.reset(); }

private:
    enum class Test { none, latency, room };

    void start (Test);
    void finishLatency (const InputTest&);
    void finishRoom (const InputTest&);
    void showRoom();
    juce::String describeRumble (const juce::AudioBuffer<float>&, double rate);
    void showFilter();
    void changeFilter();
    void chooseMode();
    void showTuned (const LatencyTuner::Result&);
    juce::String describeLevel (bool hasInput) const;
    juce::String describeSpace() const;

    Session& session;
    PlaybackEngine& engine;
    DeviceIO& output;
    juce::AudioDeviceManager& devices;
    LatencyTuner tuner { devices };
    const juce::File room;

    InputCheck check;
    float shown = 0.0f, held = 0.0f;                        // levels
    double heldUntil = 0.0;
    Test test = Test::none;
    double testEnd = 0.0;                                   // when the device must have given up
    int ticks = 0;
    double mains = 50.0;                                    // 60 in some countries
    juce::Rectangle<int> meterArea;
    std::vector<juce::Rectangle<int>> lines;                // between the sections

    juce::Label input, level, cutTitle, latencyTitle, delay, latency, latencyInfo, roomTitle, roomInfo, keepTitle, keepInfo, space;
    juce::TextButton deviceButton { utf8 ("Audiogerät...") }, latencyButton { "Latenz messen" }, tuneButton { "Latenz verringern" }, roomButton { "Raum aufnehmen" }, keepButton { "Letzte 30 s sichern" };
    juce::ToggleButton monitoring { "Monitoring" }, direct { "Monitoring ohne Plugins" }, hum { "Netzbrummen filtern" };
    juce::ComboBox lowCut;
    juce::Slider correction { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RecordPanel)
};
