#include "InstrumentRackPanel.h"
#include "engine/RecordedInstruments.h"
#include "engine/StudioLibrary.h"

#include <algorithm>

InstrumentRackPanel::InstrumentRackPanel (Session& s, PlaybackEngine& e, PluginRack& pr)
    : session (s), engine (e), pluginRack (pr)
{
    setOpaque (true);
    setWantsKeyboardFocus (false);

    headerLabel.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    headerLabel.setColour (juce::Label::textColourId, Colours::dim);
    addAndMakeVisible (headerLabel);

    addButton.setTooltip (utf8 ("Neues Instrument, Sampler, Synth oder Drum Machine ins Instrument Rack laden"));
    addButton.setWantsKeyboardFocus (false);
    addButton.onClick = [this]
    {
        if (onAddInstrument)
            onAddInstrument (addButton);
    };
    addAndMakeVisible (addButton);

    list.setRowHeight (cardHeight);
    list.setOutlineThickness (0);
    list.setColour (juce::ListBox::backgroundColourId, Colours::panel);
    addAndMakeVisible (list);

    refresh();
}

InstrumentRackPanel::~InstrumentRackPanel()
{
    list.setModel (nullptr);
}

juce::Colour InstrumentRackPanel::typeAccent (InstrumentInstance::Type t)
{
    switch (t)
    {
        case InstrumentInstance::Type::synth:       return juce::Colour (0xff4ea1d3); // cool steel cyan
        case InstrumentInstance::Type::sampler:     return juce::Colour (0xffc99352); // warm studio amber
        case InstrumentInstance::Type::drumMachine: return juce::Colour (0xffc4625a); // muted studio coral
        case InstrumentInstance::Type::plugin:      return juce::Colour (0xff8c96a8); // gunmetal silver
    }

    return Colours::accent;
}

InstrumentRackPanel::CardRects InstrumentRackPanel::layoutCard (int width, int height)
{
    CardRects r;
    r.card = juce::Rectangle<int> (width, height).reduced (6, 4);
    auto inner = r.card.reduced (10, 6).withTrimmedLeft (4);

    auto top = inner.removeFromTop (24);
    r.delBtn = top.removeFromRight (22);
    top.removeFromRight (4);
    r.dupBtn = top.removeFromRight (42);
    top.removeFromRight (4);
    r.editBtn = top.removeFromRight (52);

    inner.removeFromTop (6);
    auto bottom = inner.removeFromTop (22);
    const int gap = 4;
    const int totalW = bottom.getWidth();
    const int presetW = juce::jmax (64, totalW * 34 / 100);
    const int trackW = juce::jmax (60, totalW * 30 / 100);
    const int midiW = juce::jmax (46, totalW * 18 / 100);

    r.presetBtn = bottom.removeFromLeft (presetW);
    bottom.removeFromLeft (gap);
    r.trackBtn = bottom.removeFromLeft (trackW);
    bottom.removeFromLeft (gap);
    r.midiBtn = bottom.removeFromLeft (midiW);
    bottom.removeFromLeft (gap);
    r.outBtn = bottom;
    return r;
}

void InstrumentRackPanel::selectInstance (juce::int64 instanceId)
{
    selectedId = instanceId;
    const auto& rack = session.getSong().instrumentRack;

    for (int i = 0; i < (int) rack.size(); ++i)
        if (rack[(size_t) i].id == instanceId)
        {
            list.selectRow (i);
            list.scrollToEnsureRowIsOnscreen (i);
            break;
        }

    repaint();
}

void InstrumentRackPanel::refresh()
{
    const auto& rack = session.getSong().instrumentRack;
    headerLabel.setText ("INSTANZEN (" + juce::String ((int) rack.size()) + ")", juce::dontSendNotification);
    list.updateContent();

    if (selectedId != 0)
    {
        bool found = false;
        for (int i = 0; i < (int) rack.size(); ++i)
            if (rack[(size_t) i].id == selectedId)
            {
                list.selectRow (i, false, true);
                found = true;
                break;
            }

        if (! found)
            selectedId = 0;
    }

    list.repaint();
    repaint();
}

int InstrumentRackPanel::getNumRows()
{
    return (int) session.getSong().instrumentRack.size();
}

void InstrumentRackPanel::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    const auto& song = session.getSong();
    if (! juce::isPositiveAndBelow (row, (int) song.instrumentRack.size()))
        return;

    const auto& inst = song.instrumentRack[(size_t) row];
    const auto r = layoutCard (width, height);
    const auto accent = typeAccent (inst.type);

    g.setColour (selected ? Colours::raised : Colours::lane);
    g.fillRoundedRectangle (r.card.toFloat(), 5.0f);
    g.setColour (selected ? accent.withAlpha (0.8f) : Colours::line);
    g.drawRoundedRectangle (r.card.toFloat().reduced (0.5f), 5.0f, 1.0f);

    // Metallic type indicator bar on left
    g.setColour (accent);
    g.fillRoundedRectangle ((float) r.card.getX() + 1.0f, (float) r.card.getY() + 1.0f, 4.0f, (float) r.card.getHeight() - 2.0f, 2.0f);

    // Top row: ID + Name + Type pill
    auto titleArea = r.card.reduced (10, 6).withTrimmedLeft (4).withHeight (24);
    titleArea.setRight (r.editBtn.getX() - 6);

    const auto idText = "#" + juce::String (row + 1);
    g.setColour (Colours::dim);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    const int idW = 24;
    g.drawText (idText, titleArea.removeFromLeft (idW), juce::Justification::centredLeft);

    const auto typeText = inst.getTypeName().toUpperCase();
    g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
    const int typeW = juce::jmin (92, juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), typeText) + 12);
    auto badge = titleArea.removeFromRight (typeW).reduced (0, 4);
    g.setColour (accent.withAlpha (0.18f));
    g.fillRoundedRectangle (badge.toFloat(), 3.0f);
    g.setColour (accent.brighter (0.25f));
    g.drawText (typeText, badge, juce::Justification::centred, false);
    titleArea.removeFromRight (6);

    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (13.5f, juce::Font::bold));
    g.drawText (inst.name, titleArea, juce::Justification::centredLeft, true);

    const auto drawMiniBtn = [&g] (juce::Rectangle<int> b, const juce::String& label, juce::Colour textCol, juce::Colour bg)
    {
        g.setColour (bg);
        g.fillRoundedRectangle (b.toFloat(), 3.0f);
        g.setColour (Colours::line);
        g.drawRoundedRectangle (b.toFloat().reduced (0.5f), 3.0f, 1.0f);
        g.setColour (textCol);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (label, b.reduced (4, 0), juce::Justification::centred, true);
    };

    drawMiniBtn (r.editBtn, "Editor", Colours::text, Colours::key);
    drawMiniBtn (r.dupBtn, "Dupl.", Colours::dim, Colours::key);
    drawMiniBtn (r.delBtn, "x", Colours::dim, Colours::key);

    // Bottom row: Preset | Track Assignment | MIDI In | Audio Out
    const auto assignedTracks = song.getTracksForInstance (inst.id);
    juce::String trackLabel = assignedTracks.empty() ? "Zuweisen"
                            : assignedTracks.size() == 1
                                ? (song.findTrack (assignedTracks.front()) != nullptr ? song.findTrack (assignedTracks.front())->name : juce::String ("1 Spur"))
                                : juce::String ((int) assignedTracks.size()) + " Spuren";

    const auto presetLabel = inst.presetName.isNotEmpty() ? inst.presetName : juce::String ("Init");
    const auto midiLabel = inst.midiInputChannel == 0 ? juce::String ("MIDI: Alle") : "Ch " + juce::String (inst.midiInputChannel);
    const auto* outTrack = inst.audioOutput != 0 ? song.findTrack (inst.audioOutput) : nullptr;
    const auto outLabel = outTrack != nullptr ? outTrack->name : juce::String ("Master");

    drawMiniBtn (r.presetBtn, presetLabel, Colours::text, Colours::background);
    drawMiniBtn (r.trackBtn, trackLabel, assignedTracks.empty() ? Colours::dim : accent.brighter (0.2f), Colours::background);
    drawMiniBtn (r.midiBtn, midiLabel, Colours::dim, Colours::background);
    drawMiniBtn (r.outBtn, outLabel, Colours::dim, Colours::background);
}

void InstrumentRackPanel::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    const auto& rack = session.getSong().instrumentRack;
    if (! juce::isPositiveAndBelow (row, (int) rack.size()))
        return;

    const auto inst = rack[(size_t) row];
    selectedId = inst.id;

    if (e.mods.isPopupMenu())
    {
        showContextMenu (inst, e.getScreenPosition());
        return;
    }

    const auto r = layoutCard (list.getVisibleRowWidth(), cardHeight);
    const auto p = e.getPosition();

    if (r.editBtn.contains (p))
    {
        if (onOpenEditor)
            onOpenEditor (inst.id);
        return;
    }

    if (r.dupBtn.contains (p))
    {
        if (! session.isRecording())
        {
            juce::int64 made = 0;
            session.edit ([&] (Song& song) { made = song.duplicateInstrumentInstance (inst.id); });
            if (made != 0)
                selectInstance (made);
        }
        return;
    }

    if (r.delBtn.contains (p))
    {
        if (! session.isRecording())
            session.edit ([id = inst.id] (Song& song) { song.removeInstrumentInstance (id); });
        return;
    }

    if (r.presetBtn.contains (p))
    {
        showPresetMenu (inst, e.getScreenPosition());
        return;
    }

    if (r.trackBtn.contains (p))
    {
        showTrackAssignMenu (inst, e.getScreenPosition());
        return;
    }

    if (r.midiBtn.contains (p))
    {
        showMidiChannelMenu (inst, e.getScreenPosition());
        return;
    }

    if (r.outBtn.contains (p))
    {
        showAudioOutputMenu (inst, e.getScreenPosition());
        return;
    }
}

void InstrumentRackPanel::listBoxItemDoubleClicked (int row, const juce::MouseEvent&)
{
    const auto& rack = session.getSong().instrumentRack;
    if (juce::isPositiveAndBelow (row, (int) rack.size()) && onOpenEditor)
        onOpenEditor (rack[(size_t) row].id);
}

void InstrumentRackPanel::selectedRowsChanged (int row)
{
    const auto& rack = session.getSong().instrumentRack;
    if (juce::isPositiveAndBelow (row, (int) rack.size()))
        selectedId = rack[(size_t) row].id;
}

void InstrumentRackPanel::showPresetMenu (const InstrumentInstance& inst, juce::Point<int> screenPos)
{
    if (session.isRecording())
        return;

    if (inst.type == InstrumentInstance::Type::plugin)
    {
        if (onOpenEditor)
            onOpenEditor (inst.id);
        return;
    }

    juce::PopupMenu menu;

    // Show curated presets for this specific StudioLibrary instrument first
    if (inst.instrumentId.isNotEmpty())
    {
        if (const auto* entry = StudioLibrary::get().find (inst.instrumentId); entry != nullptr && ! entry->presets.empty())
        {
            menu.addSectionHeader (entry->name + " Presets");
            for (const auto& preset : entry->presets)
            {
                menu.addItem (preset.name, true, inst.presetName == preset.name, [this, id = inst.id, preset]
                {
                    session.edit ([&] (Song& song) { song.applyPresetToInstance (id, preset.instrument, preset.name); });
                });
            }
            menu.addSeparator();
        }
    }

    if (inst.type == InstrumentInstance::Type::synth)
    {
        for (const auto& [name, patch] : SynthPatch::getPresets())
        {
            const auto label = utf8 (name);
            Instrument presetInst;
            presetInst.type = Instrument::Type::synth;
            presetInst.synth = patch;
            menu.addItem (label, true, inst.presetName == label, [this, id = inst.id, label, presetInst]
            {
                session.edit ([&] (Song& song) { song.applyPresetToInstance (id, presetInst, label); });
            });
        }
    }
    else if (inst.type == InstrumentInstance::Type::drumMachine)
    {
        for (int kit = 0; kit < Instrument::numKits; ++kit)
        {
            const auto label = juce::String ("Kit ") + Instrument::getKitName (kit);
            const auto presetInst = Instrument::makeDrums (kit);
            menu.addItem (label, true, inst.instrument.getKit() == kit, [this, id = inst.id, label, presetInst]
            {
                session.edit ([&] (Song& song) { song.applyPresetToInstance (id, presetInst, label); });
            });
        }
    }
    else if (inst.type == InstrumentInstance::Type::sampler)
    {
        for (int i = 0; i < (int) RecordedInstrument::getAll().size(); ++i)
        {
            const auto label = juce::String (RecordedInstrument::getAll()[(size_t) i].name);
            const auto presetInst = RecordedInstrument::make (i);
            menu.addItem (label, true, inst.instrument.sampler.builtIn == Instrument::firstRecorded + i, [this, id = inst.id, label, presetInst]
            {
                session.edit ([&] (Song& song) { song.applyPresetToInstance (id, presetInst, label); });
            });
        }
    }

    // Compatible user presets (.m4nusound) for this instrument type only
    if (getUserPresets)
    {
        bool headerAdded = false;
        for (const auto& sound : getUserPresets())
        {
            if (sound.file == juce::File() || ! inst.isPresetCompatible (sound.instrument))
                continue;

            if (! headerAdded)
            {
                menu.addSeparator();
                menu.addSectionHeader ("User Presets");
                headerAdded = true;
            }

            menu.addItem (sound.name, true, inst.presetName == sound.name, [this, id = inst.id, sound]
            {
                session.edit ([&] (Song& song) { song.applyPresetToInstance (id, sound.instrument, sound.name); });
            });
        }
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ screenPos.x, screenPos.y, 1, 1 }).withDeletionCheck (*this));
}

void InstrumentRackPanel::showTrackAssignMenu (const InstrumentInstance& inst, juce::Point<int> screenPos)
{
    if (session.isRecording())
        return;

    const auto& song = session.getSong();
    juce::PopupMenu menu;
    menu.addSectionHeader (utf8 ("Spuren zuweisen (MIDI bleibt erhalten)"));

    int eligible = 0;
    for (const auto& track : song.tracks)
    {
        if (track.role != Track::Role::track)
            continue;

        const bool hasAudio = track.isAudioTrack() && (! track.clips.empty() || ! track.takes.empty());
        if (hasAudio)
            continue;

        ++eligible;
        const bool assigned = track.instrumentInstanceId == inst.id;
        const auto kindTag = track.isMidiTrack() ? " [MIDI]" : track.isDrumTrack() ? " [Drums]" : track.isAudioTrack() ? " [Leer]" : " [Inst]";
        menu.addItem (track.name + kindTag, true, assigned, [this, trackId = track.id, instId = inst.id, assigned]
        {
            session.edit ([=] (Song& s)
            {
                if (assigned)
                    s.unassignInstrumentFromTrack (trackId);
                else
                    s.assignInstrumentToTrack (trackId, instId);
            });
        });
    }

    if (eligible == 0)
        menu.addItem ("Keine kompatible Spur vorhanden", false, false, nullptr);

    menu.addSeparator();
    menu.addItem ("Neue Spur mit diesem Instrument erstellen", [this, instId = inst.id]
    {
        if (onCreateTrackForInstance)
            onCreateTrackForInstance (instId);
    });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ screenPos.x, screenPos.y, 1, 1 }).withDeletionCheck (*this));
}

void InstrumentRackPanel::showMidiChannelMenu (const InstrumentInstance& inst, juce::Point<int> screenPos)
{
    if (session.isRecording())
        return;

    juce::PopupMenu menu;
    menu.addSectionHeader ("MIDI-Eingangskanal");
    menu.addItem ("Alle (Omni)", true, inst.midiInputChannel == 0, [this, id = inst.id]
    {
        session.edit ([id] (Song& song)
        {
            if (auto* target = song.findInstrumentInstance (id))
                target->midiInputChannel = 0;
            for (const auto trackId : song.getTracksForInstance (id))
                if (auto* t = song.findTrack (trackId))
                    t->midiChannel = 0;
        });
    });

    for (int ch = 1; ch <= 16; ++ch)
    {
        menu.addItem ("Kanal " + juce::String (ch), true, inst.midiInputChannel == ch, [this, id = inst.id, ch]
        {
            session.edit ([id, ch] (Song& song)
            {
                if (auto* target = song.findInstrumentInstance (id))
                    target->midiInputChannel = ch;
                for (const auto trackId : song.getTracksForInstance (id))
                    if (auto* t = song.findTrack (trackId))
                        t->midiChannel = ch;
            });
        });
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ screenPos.x, screenPos.y, 1, 1 }).withDeletionCheck (*this));
}

void InstrumentRackPanel::showAudioOutputMenu (const InstrumentInstance& inst, juce::Point<int> screenPos)
{
    if (session.isRecording())
        return;

    const auto& song = session.getSong();
    juce::PopupMenu menu;
    menu.addSectionHeader ("Audio-Ausgang");
    menu.addItem ("Master", true, inst.audioOutput == 0, [this, id = inst.id]
    {
        session.edit ([id] (Song& song)
        {
            if (auto* target = song.findInstrumentInstance (id))
                target->audioOutput = 0;
            for (const auto trackId : song.getTracksForInstance (id))
                if (auto* t = song.findTrack (trackId))
                    t->output = 0;
        });
    });

    for (const auto& track : song.tracks)
        if (track.role == Track::Role::group)
            menu.addItem ("Gruppe: " + track.name, true, inst.audioOutput == track.id, [this, id = inst.id, outId = track.id]
            {
                session.edit ([id, outId] (Song& song)
                {
                    if (auto* target = song.findInstrumentInstance (id))
                        target->audioOutput = outId;
                    for (const auto trackId : song.getTracksForInstance (id))
                        if (auto* t = song.findTrack (trackId))
                            t->output = outId;
                });
            });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ screenPos.x, screenPos.y, 1, 1 }).withDeletionCheck (*this));
}

void InstrumentRackPanel::showContextMenu (const InstrumentInstance& inst, juce::Point<int> screenPos)
{
    juce::PopupMenu menu;
    menu.addItem (utf8 ("Editor öffnen"), [this, id = inst.id] { if (onOpenEditor) onOpenEditor (id); });
    menu.addItem ("Umbenennen...", [this, id = inst.id] { renameInstance (id); });
    menu.addItem ("Duplizieren", ! session.isRecording(), false, [this, id = inst.id]
    {
        session.edit ([id] (Song& song) { song.duplicateInstrumentInstance (id); });
    });
    menu.addSeparator();
    menu.addItem ("Neue Spur zuweisen", ! session.isRecording(), false, [this, id = inst.id]
    {
        if (onCreateTrackForInstance)
            onCreateTrackForInstance (id);
    });
    menu.addItem ("Entfernen (MIDI-Clips bleiben erhalten)", ! session.isRecording(), false, [this, id = inst.id]
    {
        session.edit ([id] (Song& song) { song.removeInstrumentInstance (id); });
    });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ screenPos.x, screenPos.y, 1, 1 }).withDeletionCheck (*this));
}

void InstrumentRackPanel::renameInstance (juce::int64 instanceId)
{
    const auto* inst = session.getSong().findInstrumentInstance (instanceId);
    if (inst == nullptr)
        return;

    auto* window = new juce::AlertWindow ("Instrument umbenennen", "Name:", juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("name", inst->name);
    window->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Abbrechen", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<InstrumentRackPanel> (this), window, instanceId] (int res)
    {
        if (res == 1 && safe != nullptr)
        {
            const auto newName = window->getTextEditorContents ("name").trim();
            if (newName.isNotEmpty())
                safe->session.edit ([instanceId, newName] (Song& song)
                {
                    if (auto* target = song.findInstrumentInstance (instanceId))
                        target->name = newName;
                });
        }
    }), true);
}

juce::int64 InstrumentRackPanel::getInstanceAtY (int localY) const
{
    const auto listY = localY - list.getY();
    if (listY < 0)
        return 0;

    const int row = list.getRowContainingPosition (10, listY);
    const auto& rack = session.getSong().instrumentRack;
    return juce::isPositiveAndBelow (row, (int) rack.size()) ? rack[(size_t) row].id : 0;
}

//==============================================================================
bool InstrumentRackPanel::isInterestedInDragSource (const SourceDetails& details)
{
    if (session.isRecording())
        return false;

    const auto* dragged = Browser::getDragged (details);
    return dragged != nullptr && (dragged->sound.has_value() || dragged->plugin.has_value() || SampleIndex::isSample (dragged->file));
}

void InstrumentRackPanel::itemDragEnter (const SourceDetails&)  { dropping = true; repaint(); }
void InstrumentRackPanel::itemDragExit (const SourceDetails&)   { dropping = false; repaint(); }

void InstrumentRackPanel::itemDropped (const SourceDetails& details)
{
    dropping = false;
    repaint();

    const auto* dragged = Browser::getDragged (details);
    if (dragged == nullptr)
        return;

    const auto targetId = getInstanceAtY (details.localPosition.y);

    if (dragged->plugin.has_value() && onPluginDropped)
        onPluginDropped (*dragged->plugin);
    else if (dragged->sound.has_value() && onSoundDropped)
        onSoundDropped (*dragged->sound, dragged->isPreset, targetId);
    else if (SampleIndex::isSample (dragged->file) && onSampleDropped)
        onSampleDropped (dragged->file, targetId);
}

bool InstrumentRackPanel::isInterestedInFileDrag (const juce::StringArray& files)
{
    return ! session.isRecording() && files.size() == 1 && SampleIndex::isSample (juce::File (files[0]));
}

void InstrumentRackPanel::fileDragEnter (const juce::StringArray&, int, int) { dropping = true; repaint(); }
void InstrumentRackPanel::fileDragExit (const juce::StringArray&)            { dropping = false; repaint(); }

void InstrumentRackPanel::filesDropped (const juce::StringArray& files, int, int y)
{
    dropping = false;
    repaint();

    if (! files.isEmpty() && SampleIndex::isSample (juce::File (files[0])) && onSampleDropped)
        onSampleDropped (juce::File (files[0]), getInstanceAtY (y));
}

//==============================================================================
void InstrumentRackPanel::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);

    if (session.getSong().instrumentRack.empty())
    {
        g.setColour (Colours::dim);
        g.setFont (juce::FontOptions (12.5f));
        g.drawFittedText (utf8 ("Noch keine Instrumente im Rack.\n\nInstrumente über \"+ Instrument\" hinzufügen\noder direkt aus dem Browser (INSTRUMENTS / SAMPLES) hierher ziehen."),
                          list.getBounds().reduced (18), juce::Justification::centred, 5);
    }
}

void InstrumentRackPanel::paintOverChildren (juce::Graphics& g)
{
    if (dropping)
    {
        g.setColour (Colours::accent);
        g.drawRect (getLocalBounds().reduced (1), 2);
    }
}

void InstrumentRackPanel::resized()
{
    auto area = getLocalBounds().reduced (8, 6);
    auto top = area.removeFromTop (26);
    addButton.setBounds (top.removeFromRight (108));
    top.removeFromRight (6);
    headerLabel.setBounds (top);
    area.removeFromTop (6);
    list.setBounds (area);
}

