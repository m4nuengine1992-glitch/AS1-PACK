#pragma once

#include "Session.h"

#include <juce_audio_utils/juce_audio_utils.h>

inline juce::String utf8 (const char* text)     { return juce::String::fromUTF8 (text); }

namespace Colours
{
const juce::Colour background { 0xff1b1e22 }, panel { 0xff25292e }, lane { 0xff16181b }, laneSelected { 0xff1d2126 },
                   line { 0xff33383e }, text { 0xffd6dade }, dim { 0xff8f979f },
                   clip { 0xff3b5268 }, clipSelected { 0xff56799a }, wave { 0xffc3d6e8 },
                   red { 0xffe03a3a }, amber { 0xffe0a03a }, green { 0xff5fae6a };
}

/** A level bar. Falls back slowly so short peaks stay visible. */
struct LevelMeter
{
    std::array<float, 2> levels {};

    void update (float left, float right) noexcept;
    void paint (juce::Graphics&, juce::Rectangle<int>) const;
};

/** Name, mixer and input of one track. */
class TrackHeader final : public juce::Component
{
public:
    TrackHeader (Session&, PlaybackEngine&, juce::int64 trackID);

    std::function<void()> onSelect;
    std::function<juce::StringArray()> getInputNames;

    juce::int64 getTrackID() const noexcept     { return trackID; }
    void refresh (bool isSelected);
    void updateMeters();

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    void editTrack (const std::function<void (Track&)>&, const juce::String& mergeKey);
    void showInputMenu();
    void showTrackMenu();

    Session& session;
    PlaybackEngine& engine;
    const juce::int64 trackID;
    bool selected = false;

    juce::Label name;
    juce::TextButton mute { "M" }, solo { "S" }, arm { "R" }, input;
    juce::Slider volume { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    juce::Slider pan { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    LevelMeter meter;
    juce::Rectangle<int> meterArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TrackHeader)
};
