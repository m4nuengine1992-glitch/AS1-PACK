#include "ClipToolbar.h"

namespace
{
using Tool = ArrangeView::Tool;
using Points = std::initializer_list<juce::Point<float>>;

void addLine (juce::Path& path, Points points, bool isClosed = false)
{
    for (bool isFirst = true; const auto& point : points)
    {
        if (std::exchange (isFirst, false))
            path.startNewSubPath (point);
        else
            path.lineTo (point);
    }

    if (isClosed)
        path.closeSubPath();
}

void addArrow (juce::Path& path, float from, float to, float y)
{
    const float back = to > from ? -3.0f : 3.0f;
    addLine (path, { { from, y }, { to, y } });
    addLine (path, { { to + back, y - 3.0f }, { to, y }, { to + back, y + 3.0f } });
}

juce::Path addLens (float cross)
{
    juce::Path p;
    p.addEllipse (3.0f, 3.0f, 10.0f, 10.0f);
    addLine (p, { { 11.8f, 11.8f }, { 17.0f, 17.0f } });
    addLine (p, { { 5.5f, 8.0f }, { 10.5f, 8.0f } });

    if (cross > 0.0f)
        addLine (p, { { 8.0f, 5.5f }, { 8.0f, 10.5f } });

    return p;
}

// All of them in a square of 20 by 20, as lines
namespace Icons
{
juce::Path cut()
{
    juce::Path p;
    addLine (p, { { 14.5f, 7.0f }, { 17.0f, 7.0f }, { 17.0f, 17.0f }, { 8.0f, 17.0f }, { 8.0f, 15.0f } });

    // What is left behind
    for (const float x : { 3.0f, 9.5f })
        for (const float y : { 3.0f, 13.0f })
            addLine (p, { { x, y }, { x + 2.5f, y } });

    for (const float x : { 3.0f, 12.0f })
        for (const float y : { 4.0f, 9.5f })
            addLine (p, { { x, y }, { x, y + 2.5f } });

    return p;
}

juce::Path copy()           { juce::Path p; p.addRectangle (3.0f, 3.0f, 9.0f, 10.0f); addLine (p, { { 14.5f, 7.0f }, { 17.0f, 7.0f }, { 17.0f, 17.0f }, { 8.0f, 17.0f }, { 8.0f, 15.0f } }); return p; }
juce::Path paste()          { juce::Path p; p.addRectangle (4.0f, 4.0f, 12.0f, 13.5f); p.addRectangle (7.5f, 2.5f, 5.0f, 3.0f); addLine (p, { { 7.0f, 10.0f }, { 13.0f, 10.0f } }); addLine (p, { { 7.0f, 13.5f }, { 13.0f, 13.5f } }); return p; }
juce::Path duplicate()      { juce::Path p; p.addRectangle (2.0f, 6.5f, 7.0f, 7.0f); addLine (p, { { 11.0f, 10.0f }, { 18.0f, 10.0f } }); addLine (p, { { 14.5f, 6.5f }, { 14.5f, 13.5f } }); return p; }
juce::Path remove()         { juce::Path p; addLine (p, { { 3.0f, 5.0f }, { 17.0f, 5.0f } }); addLine (p, { { 8.0f, 5.0f }, { 8.0f, 2.5f }, { 12.0f, 2.5f }, { 12.0f, 5.0f } }); addLine (p, { { 5.0f, 5.0f }, { 6.0f, 17.5f }, { 14.0f, 17.5f }, { 15.0f, 5.0f } }); addLine (p, { { 8.3f, 8.0f }, { 8.3f, 14.5f } }); addLine (p, { { 11.7f, 8.0f }, { 11.7f, 14.5f } }); return p; }
juce::Path normalise()      { juce::Path p; addLine (p, { { 2.0f, 3.0f }, { 18.0f, 3.0f } }); addLine (p, { { 2.0f, 17.0f }, { 18.0f, 17.0f } }); for (const auto& [x, h] : { std::pair { 4.0f, 2.0f }, { 7.0f, 4.0f }, { 10.0f, 5.5f }, { 13.0f, 3.5f }, { 16.0f, 1.5f } }) addLine (p, { { x, 10.0f - h }, { x, 10.0f + h } }); return p; }
juce::Path reverse()        { juce::Path p; addArrow (p, 14.0f, 3.0f, 10.0f); addLine (p, { { 17.0f, 4.0f }, { 17.0f, 16.0f } }); return p; }
juce::Path gainLine()       { juce::Path p; addLine (p, { { 2.0f, 15.0f }, { 6.0f, 7.5f } }); addLine (p, { { 8.5f, 7.0f }, { 11.5f, 11.0f } }); addLine (p, { { 14.0f, 10.8f }, { 18.0f, 4.0f } }); p.addEllipse (5.2f, 4.0f, 3.6f, 3.6f); p.addEllipse (11.0f, 11.0f, 3.6f, 3.6f); return p; }
juce::Path timing()         { juce::Path p; for (const float x : { 4.0f, 10.0f, 16.0f }) addLine (p, { { x, 3.0f }, { x, 17.0f } }); addLine (p, { { 4.0f, 6.0f }, { 8.0f, 10.0f }, { 4.0f, 14.0f } }); addLine (p, { { 10.0f, 7.5f }, { 13.0f, 10.0f }, { 10.0f, 12.5f } }); return p; }
juce::Path fit()            { juce::Path p; addLine (p, { { 6.0f, 3.0f }, { 2.0f, 3.0f }, { 2.0f, 7.0f } }); addLine (p, { { 14.0f, 3.0f }, { 18.0f, 3.0f }, { 18.0f, 7.0f } }); addLine (p, { { 6.0f, 17.0f }, { 2.0f, 17.0f }, { 2.0f, 13.0f } }); addLine (p, { { 14.0f, 17.0f }, { 18.0f, 17.0f }, { 18.0f, 13.0f } }); p.addRectangle (6.0f, 8.0f, 8.0f, 4.0f); return p; }
}

const std::array<std::pair<const char*, double>, 9> grids { { { "Raster: Auto", 0.0 }, { "Takt", ArrangeView::barGrid }, { "1/2", 2.0 }, { "1/4", 1.0 }, { "1/8", 0.5 }, { "1/8 Triole", 1.0 / 3.0 },
                                                              { "1/16", 0.25 }, { "1/16 Triole", 1.0 / 6.0 }, { "1/32", 0.125 } } };
constexpr int gridOff = 100;
}

juce::Path ArrangeView::getToolIcon (Tool tool)
{
    juce::Path p;

    switch (tool)
    {
        case Tool::draw:
            addLine (p, { { 3.0f, 17.0f }, { 4.0f, 13.0f }, { 13.5f, 3.5f }, { 16.5f, 6.5f }, { 7.0f, 16.0f } }, true);
            addLine (p, { { 11.3f, 5.7f }, { 14.3f, 8.7f } });
            break;

        case Tool::split:
            p.addEllipse (2.8f, 13.0f, 4.6f, 4.6f);
            p.addEllipse (12.6f, 13.0f, 4.6f, 4.6f);
            addLine (p, { { 6.6f, 13.3f }, { 13.5f, 2.5f } });
            addLine (p, { { 13.4f, 13.3f }, { 6.5f, 2.5f } });
            break;

        case Tool::erase:
            addLine (p, { { 7.5f, 16.5f }, { 3.0f, 12.0f }, { 11.0f, 4.0f }, { 17.0f, 10.0f }, { 10.5f, 16.5f } }, true);
            addLine (p, { { 7.0f, 8.0f }, { 13.0f, 14.0f } });
            break;

        case Tool::glue:
            p.addRectangle (2.0f, 4.5f, 16.0f, 11.0f);
            addArrow (p, 3.8f, 8.6f, 10.0f);
            addArrow (p, 16.2f, 11.4f, 10.0f);
            break;

        case Tool::mute:
            addLine (p, { { 2.5f, 7.5f }, { 5.5f, 7.5f }, { 10.0f, 3.5f }, { 10.0f, 16.5f }, { 5.5f, 12.5f }, { 2.5f, 12.5f } }, true);
            addLine (p, { { 13.0f, 7.8f }, { 17.4f, 12.2f } });
            addLine (p, { { 17.4f, 7.8f }, { 13.0f, 12.2f } });
            break;

        case Tool::slip:
            p.addRectangle (2.0f, 4.5f, 16.0f, 11.0f);
            addLine (p, { { 4.0f, 10.0f }, { 6.0f, 10.0f }, { 7.5f, 7.0f }, { 9.5f, 13.0f }, { 11.5f, 7.0f }, { 13.0f, 11.5f }, { 14.0f, 10.0f }, { 16.0f, 10.0f } });
            break;

        case Tool::stretch:
            addLine (p, { { 2.0f, 4.0f }, { 2.0f, 16.0f } });
            addLine (p, { { 18.0f, 4.0f }, { 18.0f, 16.0f } });
            addArrow (p, 9.0f, 4.5f, 10.0f);
            addArrow (p, 11.0f, 15.5f, 10.0f);
            break;

        case Tool::fade:
            addLine (p, { { 2.0f, 15.5f }, { 7.5f, 4.5f }, { 12.5f, 4.5f }, { 18.0f, 15.5f } }, true);
            break;

        case Tool::select:
        default:
            addLine (p, { { 5.0f, 2.5f }, { 5.0f, 15.5f }, { 8.2f, 12.5f }, { 10.6f, 17.5f }, { 12.8f, 16.5f }, { 10.5f, 11.7f }, { 14.8f, 11.5f } }, true);
            break;
    }

    return p;
}

//==============================================================================
struct ClipToolbar::IconButton final : public juce::Button
{
    explicit IconButton (juce::Path p)  : Button ({}), icon (std::move (p)) {}

    void paintButton (juce::Graphics& g, bool isOver, bool isDown) override
    {
        const auto area = getLocalBounds().toFloat().reduced (1.0f);

        if (getToggleState() || isOver || isDown)
        {
            g.setColour (getToggleState() ? Colours::accent : isDown ? Colours::clip : Colours::key);
            g.fillRoundedRectangle (area, 8.0f);
        }

        g.setColour ((getToggleState() ? Colours::onAccent : Colours::text).withMultipliedAlpha (isEnabled() ? 1.0f : 0.35f));
        g.strokePath (icon, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                      juce::AffineTransform::translation (-10.0f, -10.0f).scaled (1.08f).translated (area.getCentre()));
    }

    const juce::Path icon;
};

ClipToolbar::ClipToolbar (Session& s, ArrangeView& a)  : session (s), arrange (a)
{
    Group mouse { {}, 35, 0 }, clips { {}, 35, 1 }, sound { {}, 35, 6 }, values { {}, 128, 5 }, vocals { {}, 78, 3 }, shown { {}, 35, 4 }, raster { {}, 116, 2 }, zoom { {}, 35, 7 };

    for (const auto& [tool, action, text] : std::initializer_list<std::tuple<Tool, Action, const char*>> {
             { Tool::select, Action::toolSelect, "Auswahl: verschieben, kürzen, Fades" },
             { Tool::draw, Action::toolDraw, "Zeichnen: leeres Pattern auf einer Instrumentenspur aufziehen" },
             { Tool::split, Action::toolSplit, "Teilen: Clip an der Klickstelle schneiden" },
             { Tool::erase, Action::toolErase, "Löschen: Clips anklicken oder überstreichen" },
             { Tool::glue, Action::toolGlue, "Verbinden: Clip mit dem folgenden derselben Spur zusammenfügen" },
             { Tool::mute, Action::toolMute, "Stumm: Clips anklicken oder überstreichen" },
             { Tool::slip, Action::toolSlip, "Slip: Inhalt verschieben, der Clip bleibt stehen" },
             { Tool::stretch, Action::toolStretch, "Time-Stretch: Audio-Clip dehnen oder stauchen" },
             { Tool::fade, Action::toolFade, "Fade: in der linken Hälfte Fade-In ziehen, in der rechten Fade-Out, nach oben oder unten die Kurve" } })
        tools.emplace_back (tool, &add (mouse, ArrangeView::getToolIcon (tool), text, action, [this, t = tool] { arrange.setTool (t); }));

    forClips.push_back (&add (clips, Icons::cut(), "Clips ausschneiden", Action::cut, [this] { if (arrange.cutSelection() && onCopied) onCopied(); }));
    forClips.push_back (&add (clips, Icons::copy(), "Clips kopieren", Action::copy, [this] { if (arrange.copySelection() && onCopied) onCopied(); }));
    pasteButton = &add (clips, Icons::paste(), "Am Abspielkopf einfügen", Action::paste, [this] { arrange.paste(); });
    forClips.push_back (&add (clips, Icons::duplicate(), "Clips verdoppeln", Action::duplicate, [this] { arrange.duplicateSelection(); }));
    forClips.push_back (&add (clips, Icons::remove(), "Ausgewählte Clips löschen", Action::remove, [this] { arrange.deleteSelection(); }));

    forAudio.push_back (&add (sound, Icons::normalise(), "Normalisieren auf -1 dB", Action::normalise, [this] { arrange.normaliseSelection(); }));
    forAudio.push_back (&add (sound, Icons::reverse(), "Umkehren", Action::reverse, [this] { arrange.reverseSelection(); }));

    gainButton = &add (shown, Icons::gainLine(), "Clip-Automation: Lautstärkeverlauf im Clip", Action::gainLines, [this] { arrange.showGainLines (! arrange.showsGainLines()); });
    timingButton = &add (shown, Icons::timing(), "Timing: Transienten anzeigen und verschieben", Action::timing, [this] { arrange.showTiming (! arrange.showsTiming()); });

    add (zoom, addLens (0.0f), "Verkleinern", Action::zoomOut, [this] { arrange.zoomAtPlayhead (1.0 / 1.5); });
    add (zoom, addLens (1.0f), "Vergrößern", Action::zoomIn, [this] { arrange.zoomAtPlayhead (1.5); });
    add (zoom, Icons::fit(), "Gesamten Song anzeigen", Action::zoomToFit, [this] { arrange.zoomToFit(); });

    const auto addVocal = [&] (juce::TextButton& button, const char* text, std::function<void()> click)
    {
        button.setTooltip (utf8 (text));
        button.setWantsKeyboardFocus (false);
        button.onClick = std::move (click);
        addAndMakeVisible (button);
        vocals.parts.push_back (&button);
    };
    const auto open = [] (juce::Component& button, juce::PopupMenu menu) { menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button).withDeletionCheck (button)); };
    addVocal (pauses, "Sprechpausen aus den ausgewählten Aufnahmen entfernen, das Timing bleibt erhalten", [this, open] { open (pauses, arrange.getPauseMenu()); });
    addVocal (breaths, "Atemgeräusche in den ausgewählten Aufnahmen absenken", [this, open] { open (breaths, arrange.getBreathMenu()); });
    addVocal (doubles, "Ausgewählte Doubles im Timing an die Lead-Spur angleichen", [this] { arrange.alignDoubles (doubles); });

    gain.setRange (-24.0, 24.0, 0.1);
    gain.textFromValueFunction = [] (double v) { return "Pegel " + juce::String (v > 0.04 ? "+" : "") + juce::String (v, 1).replaceCharacter ('.', ',') + " dB"; };
    gain.setTooltip (utf8 ("Pegel der ausgewählten Audio-Clips. Doppelklick: 0 dB"));
    gain.onValueChange = [this] { arrange.setSelectedGain ((float) gain.getValue()); };
    pitch.setRange (-12.0, 12.0, 1.0);
    pitch.textFromValueFunction = [] (double v) { return utf8 ("Tonhöhe ") + (v > 0.5 ? "+" : "") + juce::String (juce::roundToInt (v)) + " HT"; };
    pitch.setTooltip (utf8 ("Tonhöhe der ausgewählten Audio-Clips in Halbtönen, die Länge bleibt gleich. Doppelklick: Original"));
    pitch.onValueChange = [this] { arrange.setSelectedPitch ((float) pitch.getValue()); };

    for (auto* slider : { &gain, &pitch })
    {
        slider->setDoubleClickReturnValue (true, 0.0);
        slider->setScrollWheelEnabled (false);
        slider->setWantsKeyboardFocus (false);
        slider->setTextBoxStyle (juce::Slider::TextBoxLeft, false, 0, 0);
        slider->setTextBoxIsEditable (false);
        slider->setColour (juce::Slider::trackColourId, Colours::clip);
        slider->onDragStart = slider->onDragEnd = [this] { session.finishGesture(); };
        slider->updateText();
        addAndMakeVisible (slider);
        values.parts.push_back (slider);
    }

    for (int i = 0; i < (int) grids.size(); ++i)
        grid.addItem (grids[(size_t) i].first, i + 1);

    grid.addSeparator();
    grid.addItem ("Raster aus", gridOff);
    grid.setTooltip (utf8 ("Raster für Clips. Auto richtet sich nach dem Zoom, Alt deaktiviert es vorübergehend"));
    grid.setWantsKeyboardFocus (false);
    grid.onChange = [this]
    {
        const int id = grid.getSelectedId();

        if (id > 0 && onGrid)
            onGrid (id != gridOff, id == gridOff ? arrange.getFixedGrid() : grids[(size_t) id - 1].second);
    };
    addAndMakeVisible (grid);
    raster.parts.push_back (&grid);

    for (auto* group : { &mouse, &clips, &sound, &values, &vocals, &shown, &raster, &zoom })
        groups.push_back (std::move (*group));

    update();
}

ClipToolbar::~ClipToolbar() = default;

ClipToolbar::IconButton& ClipToolbar::add (Group& group, juce::Path icon, const char* text, std::optional<Action> action, std::function<void()> click)
{
    auto& button = *buttons.emplace_back (std::make_unique<IconButton> (std::move (icon)));
    button.setWantsKeyboardFocus (false);
    button.onClick = std::move (click);

    if (action)
    {
        Shortcuts::get().setTip (button, utf8 (text), *action);
        setControlTarget (button, "action/" + juce::String (Shortcuts::get().getEntry (*action).id));
    }

    addAndMakeVisible (button);
    group.parts.push_back (&button);
    return button;
}

void ClipToolbar::setGrid (bool isOn, double wanted)
{
    int id = isOn ? 1 : gridOff;

    for (size_t i = 0; isOn && i < grids.size(); ++i)
        if (std::abs (grids[i].second - wanted) < 1.0e-6)
            id = (int) i + 1;

    grid.setSelectedId (id, juce::dontSendNotification);
}

void ClipToolbar::update()
{
    const bool idle = ! session.isRecording();
    const auto* clip = arrange.getSelectedAudio();

    for (const auto& [tool, button] : tools)
        button->setToggleState (tool == arrange.getTool(), juce::dontSendNotification);

    for (auto* button : forClips)
        button->setEnabled (idle && arrange.hasSelection());

    for (auto* button : forAudio)
        button->setEnabled (idle && clip != nullptr);

    for (auto* button : { &pauses, &breaths, &doubles })
        button->setEnabled (idle && clip != nullptr);

    pasteButton->setEnabled (idle && arrange.canPaste());
    gainButton->setToggleState (arrange.showsGainLines(), juce::dontSendNotification);
    timingButton->setToggleState (arrange.showsTiming(), juce::dontSendNotification);

    for (const auto& [slider, value] : std::initializer_list<std::pair<juce::Slider*, float>> { { &gain, clip != nullptr ? clip->gain : 0.0f }, { &pitch, clip != nullptr ? clip->pitch : 0.0f } })
    {
        slider->setEnabled (idle && clip != nullptr);

        if (! slider->isMouseButtonDown())
            slider->setValue (value, juce::dontSendNotification);
    }
}

void ClipToolbar::resized()
{
    constexpr int gap = 17;
    int needed = 0;
    std::set<int> hidden;

    for (const auto& group : groups)
        needed += group.width * (int) group.parts.size() + gap;

    // Everything is in the menu of a clip or has a key too.
    for (int rank = 7; rank > 0 && needed - gap > getWidth(); --rank)
        for (const auto& group : groups)
            if (group.rank == rank)
            {
                hidden.insert (rank);
                needed -= group.width * (int) group.parts.size() + gap;
            }

    lines.clear();
    int x = 0;

    for (const auto& group : groups)
    {
        const bool shows = hidden.count (group.rank) == 0;

        if (shows && x > 0)
        {
            lines.push_back (x + gap / 2);
            x += gap;
        }

        for (auto* part : group.parts)
        {
            part->setVisible (shows);

            if (shows)
                part->setBounds (std::exchange (x, x + group.width), 1, group.width - (group.width > 40 ? 6 : 1), getHeight() - 7);
        }
    }

    repaint();
}

void ClipToolbar::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
    g.setColour (Colours::outline);

    for (const int x : lines)
        g.fillRect (x, 6, 1, getHeight() - 17);
}
