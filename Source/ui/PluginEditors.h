#pragma once

#include "engine/PluginHost.h"
#include <juce_audio_processors/juce_audio_processors.h>

/** Makes the windows of plugins, brings those on board to one size and takes them apart again. */
namespace PluginEditors
{
/** What a plugin on board fills when it opens, as far as its shape allows. */
constexpr int startWidth = 920, startHeight = 590;

/** Its own window, or plain rows of sliders if it has none or crashed over it. */
inline juce::AudioProcessorEditor* make (juce::AudioProcessor& processor)
{
    juce::AudioProcessorEditor* editor = nullptr;
    PluginGuard::run ([&] { editor = processor.createEditorAndMakeActive(); });
    return editor != nullptr ? editor : new juce::GenericAudioProcessorEditor (processor);
}

/** To be called before an editor is deleted. Without it the plugin believes that it is still open and never makes another one. */
inline void tellClosing (juce::AudioProcessorEditor& editor)
{
    editor.processor.editorBeingDeleted (&editor);
}

/** Shows an editor of a fixed size larger or smaller. */
class Scaled final : public juce::Component
{
public:
    explicit Scaled (juce::AudioProcessorEditor* e)  : editor (e)
    {
        scale = juce::jmin ((float) startWidth / (float) editor->getWidth(), (float) startHeight / (float) editor->getHeight());
        editor->setTransform (juce::AffineTransform::scale (scale));
        editor->setTopLeftPosition (0, 0);
        addAndMakeVisible (*editor);
        fit();
    }

    void childBoundsChanged (juce::Component*) override     { fit(); }

private:
    /** Rounded down, so that nothing shows at its edges. */
    void fit()      { setSize ((int) ((float) editor->getWidth() * scale + 0.001f), (int) ((float) editor->getHeight() * scale + 0.001f)); }

    std::unique_ptr<juce::AudioProcessorEditor> editor;
    float scale = 1.0f;
};

/** Brings an editor to the common size. Hands back what belongs into the window, which owns the editor from then on. */
inline juce::Component* fit (juce::AudioProcessorEditor* editor)
{
    const int width = editor->getWidth(), height = editor->getHeight();

    if (width <= 0 || height <= 0)
        return editor;

    if (! editor->isResizable())
        return new Scaled (editor);

    double scale = juce::jmin (startWidth / (double) width, startHeight / (double) height);

    if (const auto* limits = editor->getConstrainer())
        scale = juce::jlimit (juce::jmax (limits->getMinimumWidth() / (double) width, limits->getMinimumHeight() / (double) height),
                              juce::jmax (1.0, juce::jmin (limits->getMaximumWidth() / (double) width, limits->getMaximumHeight() / (double) height)), scale);

    editor->setSize (juce::roundToInt (width * scale), juce::roundToInt (height * scale));
    return editor;
}
}
