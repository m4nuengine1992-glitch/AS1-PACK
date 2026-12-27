#pragma once

#include "engine/PlaybackEngine.h"

#include <juce_audio_utils/juce_audio_utils.h>

/** Shows the loaded file with a playhead. Click or drag to jump. */
class WaveformView final : public juce::Component,
                           private juce::ChangeListener
{
public:
    explicit WaveformView (PlaybackEngine&);
    ~WaveformView() override;

    void setFile (const juce::File&);
    void updatePlayhead();

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    int getPlayheadX() const;

    PlaybackEngine& engine;
    juce::AudioThumbnailCache cache { 4 };
    juce::AudioThumbnail thumbnail;
    int playheadX = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WaveformView)
};
