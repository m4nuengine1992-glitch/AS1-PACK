#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include <optional>
#include <set>

/** Everything that can have a key. */
enum class Action
{
    play, record, again, keepInput, recordPanel, toStart, loop, punch, metronome, countIn, monitor,
    undo, redo, history, copy, cut, paste, selectAll, duplicate, remove, closeGap, split, marker, mute, glue, normalise, reverse,
    earlier, later, muchEarlier, muchLater, sampleEarlier, sampleLater,
    trackUp, trackDown, moveTrackUp, moveTrackDown, addTrack, trackMute, trackSolo, trackArm, duplicateTrack, freezeTrack,
    zoomIn, zoomOut, zoomToFit, snap, gainLines, timing, spectrum, tempo, flow, pocket, lyrics, editor, mixer, browser, typing,
    tracks, instrument, plugins,
    toolSelect, toolDraw, toolSplit, toolErase, toolGlue, toolMute, toolSlip, toolStretch, toolFade,
    newProject, open, save, saveAs, keepVersion, import, exportAudio, shortcuts, controllers
};

/** Which key does what. There is one set for the whole program. Message thread. */
class Shortcuts final
{
public:
    struct Entry
    {
        Action action;
        const char* id;                 // in the settings
        const char* group;
        const char* name;
        std::vector<juce::KeyPress> defaults;
        bool whileRecording = false;
        std::vector<juce::KeyPress> keys {};
    };

    Shortcuts();

    static Shortcuts& get();

    const std::vector<Entry>& getEntries() const noexcept       { return entries; }
    const Entry& getEntry (Action) const;

    /** Null if the key is free. */
    const Entry* find (const juce::KeyPress&) const;

    /** Gives an action one more key. Returns the action that had it before. */
    std::optional<Action> add (Action, const juce::KeyPress&);
    void clear (Action);
    void reset (Action);        // takes its keys back from others
    void resetAll();
    bool isChanged (Action) const;

    /** Only what differs from the defaults, so that new versions can bring new keys. */
    std::unique_ptr<juce::XmlElement> toXml() const;
    void fromXml (const juce::XmlElement*);

    /** The way it is printed on a German keyboard. */
    static juce::String describe (const juce::KeyPress&);

    /** All keys of an action, empty if there is none. */
    juce::String describe (Action) const;

    /** A text with the key behind it, for menus. */
    juce::String label (const juce::String& text, Action) const;

    /** A tooltip that always names the current key. */
    void setTip (juce::Component&, const juce::String& text, Action);

    /** Called after every change. */
    std::function<void()> onChange;

private:
    struct Tip
    {
        juce::Component::SafePointer<juce::Component> component;
        juce::String text;
        Action action;
    };

    Entry& entry (Action);
    static juce::KeyPress tidy (const juce::KeyPress&);
    void changed();
    void show (const Tip&) const;

    std::vector<Entry> entries;
    std::vector<Tip> tips;
};

/** All keys at a glance. A click on one waits for another. */
class ShortcutPanel final : public juce::Component
{
public:
    ShortcutPanel();
    ~ShortcutPanel() override;

    void resized() override;
    void paint (juce::Graphics&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void parentHierarchyChanged() override;

private:
    struct Row;

    void rebuild();
    void waitFor (std::optional<Action>);

    juce::TextEditor search;
    juce::TextButton resetButton;
    juce::Label hint;
    juce::Viewport viewport;
    juce::Component list;
    std::vector<std::unique_ptr<Row>> rows;
    std::vector<std::unique_ptr<juce::Label>> titles;
    std::optional<Action> waiting;
    juce::String message;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ShortcutPanel)
};
