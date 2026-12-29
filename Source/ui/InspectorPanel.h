#pragma once

#include "ArrangeView.h"
#include "engine/NoteTools.h"

/** Context for the selected track or clip: values and the actions that belong to them. */
class InspectorPanel final : public juce::Component
{
public:
    InspectorPanel (Session&, ArrangeView&);

    std::function<void()> onNormalise, onReverse, onMute, onAudioEditor, onPianoRoll, onQuantise;
    std::function<void()> onMonitoring, onCountIn, onPunch, onRetake, onRecordPanel;
    std::function<bool()> isMonitoring, isCountIn, isPunch;

    void setWorkspace (int);
    void refresh();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void applyGain();
    void applyPitch();
    void applyTrackVolume();
    void applyTrackPan();

    Session& session;
    ArrangeView& arrange;
    int workspace = 0;
    juce::int64 shownTrack = 0, shownClip = 0;

    juce::Label title, subtitle, kind;
    juce::Label startLabel, lengthLabel, fileLabel, rasterLabel, scaleLabel;
    juce::Slider gain { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::Slider pitch { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::Slider volume { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::Slider pan { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::TextButton normalise { "Normalisieren" }, reverse { "Umkehren" }, mute { "Stumm" }, audioEditor { "Audio-Editor" };
    juce::TextButton pianoRoll { "Piano Roll" }, quantise { "Quantisieren" };
    juce::TextButton monitoring { "Monitoring" }, countIn { utf8 ("Vorzähler") }, punch { "Punch" }, retake { "Retake" }, recordPanel { utf8 ("Pegel, Latenz und Raum") };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (InspectorPanel)
};
