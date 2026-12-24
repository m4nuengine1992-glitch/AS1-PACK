#pragma once

#include "Session.h"

#include <juce_audio_utils/juce_audio_utils.h>

inline juce::String utf8 (const char* text)     { return juce::String::fromUTF8 (text); }

// Gunmetal like the V0K4LZ faceplate. Controls are steel, without any colour. Only notes have one, between
// wine red and plum and half transparent. Bright red is for recording and clipping only.
namespace Colours
{
const juce::Colour background { 0xff171c1f }, panel { 0xff20262a }, lane { 0xff0f1213 }, laneSelected { 0xff171b1d },
                   line { 0xff2c3235 }, text { 0xffd5d9db }, dim { 0xff8b9296 }, key { 0xff2f3539 }, outline { 0xff54595e },
                   clip { 0xff3d454a }, clipSelected { 0xff5f6a70 }, wave { 0xffc3ced3 },
                   wine { 0xffb03a58 }, berry { 0xff9d3f7c }, violet { 0xff8a50aa }, plum { 0xff6a589c },
                   accent { 0xffa3adb2 }, onAccent { 0xff14181a }, red { 0xffd92f35 };
}

/** A level bar. Falls back slowly so short peaks stay visible. */
struct LevelMeter
{
    std::array<float, 2> levels {};

    void update (float left, float right) noexcept;
    void paint (juce::Graphics&, juce::Rectangle<int>) const;
};

/** Name, mixer and input of one track. Below that, a row for each take if they are shown. */
class TrackHeader final : public juce::Component
{
public:
    static constexpr int mainHeight = 78, takeHeight = 30;

    TrackHeader (Session&, PlaybackEngine&, juce::int64 trackID);

    std::function<void()> onSelect;
    std::function<void (juce::Component& button)> onAutomation;
    std::function<void()> onTakes;
    std::function<juce::StringArray()> getInputNames;

    juce::int64 getTrackID() const noexcept     { return trackID; }
    void refresh (bool isSelected);
    void setAutomationShown (bool shown)        { automation.setToggleState (shown, juce::dontSendNotification); }
    void setTakesShown (bool shown)             { takes.setToggleState (shown, juce::dontSendNotification); }
    void updateMeters();

    /** Lets a take play, all of it or only in a time range. */
    void useTake (int index, double from = 0.0, double to = 1.0e9);
    void showTakeMenu (int index, juce::int64 pieceID = 0);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    void editTrack (const std::function<void (Track&)>&, const juce::String& mergeKey);
    void showInputMenu();
    void showTrackMenu();
    void editTakes (const std::function<void (Track&, Song&)>&);
    juce::Rectangle<int> getTakeArea (int index) const  { return { 0, mainHeight + index * takeHeight, getWidth(), takeHeight }; }

    Session& session;
    PlaybackEngine& engine;
    const juce::int64 trackID;
    bool selected = false, automatedVolume = false, automatedPan = false;

    juce::Label name;
    juce::TextButton mute { "M" }, solo { "S" }, arm { "R" }, automation { "A" }, takes, input;
    juce::Label takeName;   // only there while it is being edited
    int renamedTake = -1;
    juce::Slider volume { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    juce::Slider pan { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    LevelMeter meter;
    juce::Rectangle<int> meterArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TrackHeader)
};
