#include "ArrangeView.h"

// The strip above the ruler: the parts of the song as blocks. Moving a block moves the music below it.

namespace
{
const char* const sectionNames[] { "Intro", "Part", "Hook", "Bridge", "Break", "Outro" };
}

void ArrangeView::editSections (const std::function<void (Song&)>& change)
{
    if (! session.isRecording())
        session.edit (change);
}

double ArrangeView::snapToBar (double seconds, const juce::ModifierKeys& mods) const
{
    const auto& song = session.getSong();
    const double step = mods.isAltDown() ? 1.0 : song.beatsPerBar;
    return juce::jmax (0.0, std::round (seconds / song.getBeatLength() / step) * step);
}

ArrangeView::Hit ArrangeView::hitTestSection (int x) const
{
    const auto& song = session.getSong();

    for (const auto& section : song.sections)
    {
        const int left = toX (section.start * song.getBeatLength()), right = toX (section.end * song.getBeatLength());

        if (x < left || x >= right)
            continue;

        const bool wide = right - left >= 24;
        return { section.id, wide && x < left + 6 ? Drag::sectionStart : wide && x >= right - 6 ? Drag::sectionEnd : Drag::sectionMove };
    }

    return { 0, Drag::sectionNew };
}

double ArrangeView::findSectionTarget (int x) const
{
    const auto& song = session.getSong();
    const double beat = juce::jmax (0.0, toTime (x) / song.getBeatLength());

    // Never into the middle of another part
    for (const auto& section : song.sections)
        if (beat > section.start && beat < section.end)
            return beat - section.start < section.end - beat ? section.start : section.end;

    return snapToBar (toTime (x), {});
}

void ArrangeView::startSection (const juce::MouseEvent& e)
{
    const auto hit = hitTestSection (e.x);

    if (hit.clipID == 0)
    {
        if (e.mods.isPopupMenu())
            return;

        const double bar = session.getSong().beatsPerBar, from = std::floor (juce::jmax (0.0, dragTime) / session.getSong().getBarLength() + 1.0e-9) * bar;
        draggedSection = { 0, {}, from, from };
        drag = Drag::sectionNew;
        return;
    }

    if (e.mods.isPopupMenu())
    {
        showSectionMenu (hit.clipID);
        return;
    }

    for (const auto& section : session.getSong().sections)
        if (section.id == hit.clipID)
            draggedSection = section;

    sectionTarget = draggedSection.start;
    copiesSection = false;
    drag = hit.action;
}

void ArrangeView::dragSection (const juce::MouseEvent& e)
{
    const double bar = session.getSong().beatsPerBar, beat = snapToBar (toTime (e.x), e.mods), step = e.mods.isAltDown() ? 1.0 : bar;

    if (drag == Drag::sectionNew)
        draggedSection.end = juce::jmax (draggedSection.start + bar, beat);
    else if (drag == Drag::sectionStart)
        draggedSection.start = juce::jmin (beat, draggedSection.end - step);
    else if (drag == Drag::sectionEnd)
        draggedSection.end = juce::jmax (beat, draggedSection.start + step);

    copiesSection = e.mods.isCtrlDown();
    sectionTarget = findSectionTarget (e.x);
    repaint();
}

void ArrangeView::dropSection (Drag action, const juce::MouseEvent& e)
{
    const auto section = draggedSection;
    const double beatLength = session.getSong().getBeatLength();

    if (e.getDistanceFromDragStart() < 3)
    {
        engine.seek ((action == Drag::sectionNew ? snapToBar (dragTime, e.mods) : section.start) * beatLength);
        return;
    }

    if (action == Drag::sectionNew)
    {
        juce::int64 made = 0;
        editSections ([&] (Song& s) { made = s.addSection ("Teil " + juce::String (s.sections.size() + 1), section.start, section.end); });

        // What is it?
        juce::PopupMenu menu;

        for (const auto* name : sectionNames)
            menu.addItem (name, [this, made, name] { nameSection (made, name); });

        menu.addSeparator();
        menu.addItem ("Eigener Name...", [this, made] { renameSection (made); });
        menu.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this));
    }
    else if (action == Drag::sectionMove)
    {
        if (e.mods.isCtrlDown())
            editSections ([&] (Song& s) { s.copySection (section.id, sectionTarget); });
        else if (sectionTarget < section.start - 1.0e-6 || sectionTarget > section.end + 1.0e-6)
            editSections ([&] (Song& s) { s.moveSection (section.id, sectionTarget); });
    }
    else
    {
        editSections ([&] (Song& s) { s.setSection (section); });
    }
}

void ArrangeView::nameSection (juce::int64 sectionID, const juce::String& name)
{
    if (name.isNotEmpty())
        editSections ([&] (Song& s)
        {
            if (auto* section = s.findSection (sectionID))
                section->name = name;
        });
}

void ArrangeView::renameSection (juce::int64 sectionID)
{
    const auto& song = session.getSong();

    for (const auto& section : song.sections)
        if (section.id == sectionID)
        {
            renamedSection = sectionID;
            sectionName.setText (section.name, juce::dontSendNotification);
            sectionName.setBounds (juce::jlimit (headerWidth, juce::jmax (headerWidth, getWidth() - 140), toX (section.start * song.getBeatLength())), 0, 130, sectionHeight);
            sectionName.setVisible (true);
            sectionName.showEditor();
        }
}

void ArrangeView::showSectionMenu (juce::int64 sectionID)
{
    const auto& song = session.getSong();
    Section section;

    for (const auto& s : song.sections)
        if (s.id == sectionID)
            section = s;

    juce::PopupMenu names, menu;

    for (const auto* name : sectionNames)
        names.addItem (name, true, section.name == name, [this, sectionID, name] { nameSection (sectionID, name); });

    names.addSeparator();
    names.addItem ("Eigener Name...", [this, sectionID] { renameSection (sectionID); });

    const double bars = (section.end - section.start) / song.beatsPerBar;
    menu.addSectionHeader (section.name + ", " + juce::String (bars).replaceCharacter ('.', ',') + (juce::approximatelyEqual (bars, 1.0) ? " Takt" : " Takte"));
    menu.addItem (utf8 ("Kopie dahinter einfügen"), [this, section] { editSections ([&] (Song& s) { s.copySection (section.id, section.end); }); });
    menu.addItem ("Kopie ans Ende", [this, section]
    {
        editSections ([&] (Song& s)
        {
            // The next bar after everything, parts or music
            double end = std::ceil (s.getLength() / s.getBarLength() - 1.0e-3) * s.beatsPerBar;

            for (const auto& other : s.sections)
                end = juce::jmax (end, other.end);

            s.copySection (section.id, end);
        });
    });
    menu.addItem (utf8 ("Leeren Platz dahinter einfügen"), [this, section] { editSections ([&] (Song& s) { s.insertTime (section.end, section.end - section.start); }); });
    menu.addItem ("Als Loop", [this, section]
    {
        editSections ([&] (Song& s)
        {
            s.punchIn = section.start * s.getBeatLength();
            s.punchOut = section.end * s.getBeatLength();
            s.loop = true;
            s.punch = false;
        });
    });
    menu.addSubMenu ("Name", names);
    menu.addSeparator();
    menu.addItem (utf8 ("Nur die Markierung löschen"), [this, sectionID] { editSections ([=] (Song& s) { s.removeSection (sectionID, false); }); });
    menu.addItem (utf8 ("Teil mit Inhalt löschen, Rest rückt auf"), [this, sectionID] { editSections ([=] (Song& s) { s.removeSection (sectionID, true); }); });
    menu.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this));
}

void ArrangeView::paintSections (juce::Graphics& g)
{
    const auto strip = getLocalBounds().withHeight (sectionHeight).withTrimmedLeft (headerWidth).withTrimmedRight (barSize);
    const juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (strip);
    g.setColour (Colours::lane);
    g.fillRect (strip);

    const auto& song = session.getSong();
    const double beat = song.getBeatLength();
    const auto paintSection = [&] (const Section& section, juce::Colour fill)
    {
        const auto area = juce::Rectangle<int>::leftTopRightBottom (toX (section.start * beat), 1, toX (section.end * beat) - 1, sectionHeight - 1);
        g.setColour (fill);
        g.fillRoundedRectangle (area.toFloat(), 3.0f);
        const int textX = juce::jmax (area.getX(), strip.getX()) + 8;
        g.setColour (Colours::text);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText (section.name, textX, area.getY(), area.getRight() - textX - 4, area.getHeight(), juce::Justification::centredLeft);
    };
    const bool moving = drag >= Drag::sectionNew;

    for (const auto& section : song.sections)
        if (! moving || drag == Drag::sectionMove || section.id != draggedSection.id)
            paintSection (section, moving && section.id == draggedSection.id ? Colours::clipSelected : Colours::clip);

    if (moving && drag != Drag::sectionMove && draggedSection.end > draggedSection.start)
        paintSection (draggedSection, Colours::clipSelected);

    if (drag == Drag::sectionMove && (copiesSection || sectionTarget < draggedSection.start - 1.0e-6 || sectionTarget > draggedSection.end + 1.0e-6))
    {
        const int x = toX (sectionTarget * beat);
        g.setColour (Colours::background);
        g.fillRect (x, 0, copiesSection ? 96 : 60, sectionHeight);
        g.setColour (Colours::text);
        g.fillRect (x - 1, 0, 3, sectionHeight);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (copiesSection ? "Kopie hierhin" : "Hierhin", x + 6, 0, 120, sectionHeight, juce::Justification::centredLeft);
    }

    if (song.sections.empty() && ! moving)
    {
        g.setColour (Colours::outline);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (utf8 ("Songteile: hier ziehen für Intro, Part, Hook"), strip.withTrimmedLeft (8), juce::Justification::centredLeft);
    }
}
