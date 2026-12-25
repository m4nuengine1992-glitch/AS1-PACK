#pragma once

#include "SongOverview.h"
#include "../engine/Loudness.h"

/** A finished song next to the mix: its waveform, a switch between the two, and how loud both are. */
class ReferencePanel final : public juce::Component,
                             private juce::ChangeListener
{
public:
    ReferencePanel (Session&, PlaybackEngine&);
    ~ReferencePanel() override;

    int getIdealHeight() const                                          { return session.getSong().reference != juce::File() ? 60 : 27; }

    /** Call regularly while it is on screen. */
    void update();

    /** Back to the mix. For when this is out of sight, because then nothing shows what is heard. */
    void stopListening()                                                { listen (false); }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent& e) override                 { mouseDown (e); }
    void mouseUp (const juce::MouseEvent&) override                     { session.finishGesture(); }

private:
    /** Read and measured on a thread of its own. */
    struct Loaded
    {
        Sample sample;
        double loudness = Loudness::nothing, truePeak = Loudness::nothing;  // LUFS and dB
        std::vector<float> shape;                                           // the peak of each column
    };

    void changeListenerCallback (juce::ChangeBroadcaster*) override     { refresh(); }
    void refresh();
    void load();
    void choose();
    void listen (bool);
    void setGain();
    double getLength() const;

    Session& session;
    PlaybackEngine& engine;
    juce::TextButton toggle, choice, remove, matched;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::File file;                        // the one that is loaded or on its way
    double rate = 0.0;
    int latest = 0;                         // counts loads, an older one that comes in late is dropped
    bool loading = false, wasPlaying = false, wasMatched = true;
    Loaded loaded;
    std::unique_ptr<Loudness> mix;
    juce::AudioBuffer<float> heard;
    double mixLoudness = Loudness::nothing, mixRate = 0.0, shownAt = -1.0;
    juce::uint32 lastMeasured = 0;
    juce::Rectangle<int> wave, text;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReferencePanel)
};
