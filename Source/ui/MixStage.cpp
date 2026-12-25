#include "MixStage.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr float lowestDb = -60.0f, highestDb = 6.0f, curve = 40.0f;

/** 0 far away and silent, 1 right in front. The usual range takes up most of the way. */
float toNearness (float decibels)
{
    const float floor = std::pow (10.0f, (lowestDb - highestDb) / curve);
    return juce::jlimit (0.0f, 1.0f, (std::pow (10.0f, (decibels - highestDb) / curve) - floor) / (1.0f - floor));
}

float fromNearness (float nearness)
{
    const float floor = std::pow (10.0f, (lowestDb - highestDb) / curve);
    return juce::jlimit (lowestDb, highestDb, highestDb + curve * std::log10 (juce::jlimit (0.0f, 1.0f, nearness) * (1.0f - floor) + floor));
}

juce::String toDecibels (double v)      { return v <= Song::silentDb ? juce::String ("aus") : juce::String (v, 1).replaceCharacter ('.', ',') + " dB"; }

juce::String toSide (double v)
{
    const int percent = juce::roundToInt (std::abs (v) * 100.0);
    return percent == 0 ? juce::String ("Mitte") : (v < 0.0 ? "L " : "R ") + juce::String (percent);
}

/** A small drawing for what a plugin does. */
juce::Path getSign (const juce::String& name)
{
    static const std::vector<std::pair<const char*, const char*>> signs {
        { "limit", "M2 6 H58 M4 30 L14 6 M14 30 L24 6 M24 30 L34 6 M34 30 L44 6 M44 30 L54 6" },
        { "de-ess", "M2 17 L8 17 L12 9 L16 25 L20 9 L24 25 L28 13 L32 21 L36 17 L58 17" },
        { "eq", "M2 24 H16 C22 24 26 5 31 5 C36 5 37 24 43 24 H58" },
        { "kompressor", "M2 30 L30 12 L58 6 M30 12 V30" }, { "comp", "M2 30 L30 12 L58 6 M30 12 V30" }, { "fet", "M2 30 L30 12 L58 6 M30 12 V30" },
        { "sat", "M2 30 C20 30 24 4 58 4" }, { "drive", "M2 30 C20 30 24 4 58 4" },
        { "hall", "M4 32 V16 C10 0 50 0 56 16 V32 M14 32 V20 C18 8 42 8 46 20 V32 M23 32 V24 C25 17 35 17 37 24 V32" }, { "reverb", "M4 32 V16 C10 0 50 0 56 16 V32 M14 32 V20 C18 8 42 8 46 20 V32" },
        { "delay", "M6 4 V30 M20 8 V26 M33 12 V22 M45 14 V20 M55 16 V18" }, { "echo", "M6 4 V30 M20 8 V26 M33 12 V22 M45 14 V20 M55 16 V18" },
        { "pitch", "M2 14 C8 0 16 0 22 14 C28 28 36 28 42 14 M16 24 C22 10 30 10 36 24 C42 34 50 34 56 24" } };
    const auto text = name.toLowerCase();

    for (const auto& [word, shape] : signs)
        if (text.contains (word))
            return juce::Drawable::parseSVGPath (shape);

    return juce::Drawable::parseSVGPath ("M2 17 H14 L20 6 L30 28 L38 10 L43 17 H58");
}
}

//==============================================================================
MixField::MixField (Session& s, PlaybackEngine& e)  : session (s), engine (e)
{
    setTooltip (utf8 ("Ziehen: Pan und Pegel. Mausrad: Hall. Doppelklick: Pan auf Mitte, Pegel auf 0 dB"));
}

bool MixField::isShown (const Track& track) const
{
    return ! session.getSong().isFolded (track);
}

std::pair<float, float> MixField::getLevels (const Track& track) const
{
    if (track.volumeCurve.isEmpty() && track.panCurve.isEmpty())
        return { track.volume, track.pan };

    const auto shown = engine.getShownLevels (track.id);
    return { track.volumeCurve.isEmpty() ? track.volume : shown.first, track.panCurve.isEmpty() ? track.pan : shown.second };
}

juce::Point<float> MixField::getPoint (const Track& track) const
{
    const auto area = getArea();
    const auto [volume, pan] = getLevels (track);
    return { area.getCentreX() + pan * area.getWidth() * 0.5f, area.getY() + toNearness (volume) * area.getHeight() };
}

juce::Point<float> MixField::getPlace (const Track& track) const
{
    // Tracks on the same spot stand next to each other. The one that is being moved is where it belongs.
    std::vector<juce::Point<float>> taken;

    if (const auto* moving = session.getSong().findTrack (dragged); moving != nullptr && dragged != Song::masterID)
    {
        if (track.id == dragged)
            return getPoint (track);

        taken.push_back (getPoint (*moving));
    }

    for (const auto& other : session.getSong().tracks)
    {
        if (! isShown (other) || other.id == dragged)
            continue;

        const auto wanted = getPoint (other);
        auto place = wanted;

        for (int i = 1; i <= 12 && std::any_of (taken.begin(), taken.end(), [&] (auto point) { return point.getDistanceFrom (place) < radius * 1.5f; }); ++i)
            place = wanted.translated ((float) ((i + 1) / 2) * (i % 2 == 1 ? 1.0f : -1.0f) * (radius * 2.0f + 6.0f), 0.0f);

        if (other.id == track.id)
            return place;

        taken.push_back (place);
    }

    return getPoint (track);
}

const Track* MixField::findTrackAt (juce::Point<float> point) const
{
    // The one on top first
    const auto& tracks = session.getSong().tracks;

    if (const auto* chosen = session.getSong().findTrack (selected); chosen != nullptr && selected != Song::masterID && isShown (*chosen) && getPlace (*chosen).getDistanceFrom (point) <= radius)
        return chosen;

    for (auto track = tracks.rbegin(); track != tracks.rend(); ++track)
        if (isShown (*track) && getPlace (*track).getDistanceFrom (point) <= radius)
            return &*track;

    return nullptr;
}

void MixField::update()
{
    bool changed = false;

    for (const auto& track : session.getSong().tracks)
    {
        const float peak = juce::jmax (engine.getTrackPeak (track.id, 0), engine.getTrackPeak (track.id, 1));
        const float now = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (peak, -48.0f) + 48.0f) / 48.0f);
        auto& level = levels[track.id];
        const float next = juce::jmax (now, level - 0.06f);
        changed = changed || std::abs (next - level) > 0.004f || ! track.volumeCurve.isEmpty() || ! track.panCurve.isEmpty();
        level = juce::jmax (0.0f, next);
    }

    if (changed)
        repaint();
}

void MixField::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const auto area = getArea();
    g.setColour (Colours::panel);
    g.fillRoundedRectangle (bounds, 8.0f);

    {
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (getLocalBounds());

        // Lines of the same level, like rows in front of a stage
        for (const float decibels : { 0.0f, -6.0f, -12.0f, -24.0f })
        {
            const float y = area.getY() + toNearness (decibels) * area.getHeight();
            juce::Path row;
            row.startNewSubPath (bounds.getX(), y);
            row.lineTo (bounds.getRight(), y);
            g.setColour (Colours::line.brighter (decibels >= 0.0f ? 0.25f : 0.0f));
            g.strokePath (row, juce::PathStrokeType (decibels >= 0.0f ? 1.5f : 1.0f));
            g.setColour (Colours::dim.withAlpha (0.8f));
            g.setFont (juce::FontOptions (12.0f));
            g.drawText (juce::String (juce::roundToInt (decibels)) + " dB", juce::Rectangle<float> (bounds.getX() + 10.0f, y - 16.0f, 60.0f, 15.0f), juce::Justification::centredLeft, false);
        }

        g.setColour (Colours::line);
        g.fillRect (area.getCentreX() - 0.5f, bounds.getY(), 1.0f, bounds.getHeight());
    }

    g.setColour (Colours::dim);
    g.setFont (juce::FontOptions (14.0f));
    const auto edge = bounds.reduced (12.0f, 8.0f);
    g.drawText ("Links", edge, juce::Justification::bottomLeft);
    g.drawText ("Rechts", edge, juce::Justification::bottomRight);
    g.drawText ("Leise", edge, juce::Justification::centredTop);
    g.drawText ("Laut", edge, juce::Justification::centredBottom);

    const auto& song = session.getSong();
    std::vector<const Track*> order;

    for (const auto& track : song.tracks)
        if (isShown (track) && track.id != selected)
            order.push_back (&track);

    if (const auto* chosen = song.findTrack (selected); chosen != nullptr && selected != Song::masterID && isShown (*chosen))
        order.push_back (chosen);

    for (const auto* track : order)
        if (const float amount = getRoom ? getRoom (*track) : 0.0f; amount > 0.0f)
        {
            const float size = radius + 6.0f + amount * 0.42f;
            g.setColour (Stage::getTint (*track).withAlpha (track->mute ? 0.08f : 0.2f));
            g.fillEllipse (juce::Rectangle<float> (size * 2.0f, size * 2.0f).withCentre (getPlace (*track)));
        }

    for (const auto* track : order)
    {
        const auto point = getPlace (*track), exactly = getPoint (*track);
        const bool heard = song.isAudible (*track), chosen = track->id == selected;
        const auto tint = Stage::getTint (*track);
        const auto found = levels.find (track->id);
        const auto body = juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (point);

        if (exactly.getDistanceFrom (point) > 1.0f)
        {
            g.setColour (tint.withAlpha (0.6f));
            g.drawLine ({ point, exactly }, 2.0f);
            g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre (exactly));
        }

        if (found != levels.end() && found->second > 0.01f)
        {
            // The louder at the moment, the wider the ring
            g.setColour (juce::Colours::white.withAlpha (0.5f * found->second));
            g.drawEllipse (body.expanded (3.0f + 5.0f * found->second), 2.0f);
        }

        g.setColour (Colours::panel);
        g.fillEllipse (body);
        g.setColour (tint.withAlpha (heard ? 0.9f : 0.25f));
        g.fillEllipse (body);

        if (chosen || track->id == hovered)
        {
            g.setColour (chosen ? juce::Colours::white : Colours::text.withAlpha (0.6f));
            g.drawEllipse (body, chosen ? 2.0f : 1.2f);
        }

        g.setColour (heard ? juce::Colours::white : Colours::dim);
        g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        g.drawFittedText (track->name, body.reduced (4.0f, 10.0f).toNearestInt(), juce::Justification::centred, 2, 0.7f);

        if (track->id == dragged)
        {
            const auto [volume, pan] = getLevels (*track);
            const juce::Rectangle<float> note (point.x - 60.0f, point.y - radius - 25.0f, 120.0f, 20.0f);
            g.setColour (Colours::lane.withAlpha (0.9f));
            g.fillRoundedRectangle (note, 4.0f);
            g.setColour (Colours::text);
            g.drawText (toDecibels (volume) + "   " + toSide (pan), note, juce::Justification::centred, false);
        }
    }

    if (order.empty())
    {
        g.setColour (Colours::dim);
        g.setFont (juce::FontOptions (16.0f));
        g.drawText ("Keine Spuren", bounds, juce::Justification::centred);
    }
}

void MixField::mouseDown (const juce::MouseEvent& e)
{
    session.finishGesture();
    dragged = 0;

    if (const auto* track = findTrackAt (e.position))
    {
        const auto place = getPlace (*track);
        dragged = track->id;
        grabbed = place - e.position;

        if (onSelect)
            onSelect (track->id);
    }
}

void MixField::mouseDrag (const juce::MouseEvent& e)
{
    if (dragged == 0 || e.getDistanceFromDragStart() < 3)
        return;

    const auto area = getArea();
    const auto point = e.position + grabbed;
    float pan = juce::jlimit (-1.0f, 1.0f, (point.x - area.getCentreX()) / (area.getWidth() * 0.5f)), volume = fromNearness ((point.y - area.getY()) / area.getHeight());

    // The middle and 0 dB are easy to hit.
    pan = std::abs (pan) < 0.025f ? 0.0f : std::round (pan * 100.0f) * 0.01f;
    volume = std::abs (volume) < 0.25f ? 0.0f : std::round (volume * 10.0f) * 0.1f;
    session.edit ([=, id = dragged] (Song& song)
    {
        if (auto* track = song.findTrack (id))
        {
            if (track->panCurve.isEmpty())
                track->pan = pan;

            if (track->volumeCurve.isEmpty())
                track->volume = volume;
        }
    }, "place" + juce::String (dragged));
    repaint();
}

void MixField::mouseUp (const juce::MouseEvent&)
{
    session.finishGesture();
    dragged = 0;
    repaint();
}

void MixField::mouseMove (const juce::MouseEvent& e)
{
    const auto* track = findTrackAt (e.position);

    if (const auto id = track != nullptr ? track->id : 0; std::exchange (hovered, id) != id)
    {
        setMouseCursor (id != 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void MixField::mouseExit (const juce::MouseEvent&)
{
    hovered = 0;
    repaint();
}

void MixField::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (const auto* track = findTrackAt (e.position))
        session.edit ([id = track->id] (Song& song)
        {
            auto& t = *song.findTrack (id);

            if (t.panCurve.isEmpty())
                t.pan = 0.0f;

            if (t.volumeCurve.isEmpty())
                t.volume = 0.0f;
        });
}

void MixField::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (const auto* track = findTrackAt (e.position); track != nullptr && onRoom && getRoom)
        onRoom (track->id, juce::jlimit (0.0f, 100.0f, std::round (getRoom (*track)) + (wheel.deltaY > 0.0f ? 4.0f : -4.0f)));
}

//==============================================================================
struct MixStage::PluginRow final : public juce::Component,
                                   public juce::SettableTooltipClient
{
    explicit PluginRow (MixStage& s) : stage (s) {}

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().withTrimmedBottom (5);
        const float strength = bypass || failed ? 0.4f : 1.0f;
        g.setColour (isMouseOver (true) ? Colours::key : Colours::panel);
        g.fillRoundedRectangle (area.toFloat(), 6.0f);
        const auto light = juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ 15.0f, (float) area.getCentreY() });
        g.setColour (Colours::wave.withMultipliedAlpha (strength));

        if (bypass || failed)
            g.drawEllipse (light, 1.3f);
        else
            g.fillEllipse (light);

        g.setColour (Colours::text.withAlpha (strength));
        auto rest = area.withTrimmedLeft (32);
        const auto place = rest.removeFromLeft (50).withSizeKeepingCentre (48, 28).toFloat();
        g.strokePath (sign, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), juce::AffineTransform::scale (place.getWidth() / 60.0f, place.getHeight() / 34.0f).translated (place.getX(), place.getY()));
        g.setFont (juce::FontOptions (16.0f, juce::Font::bold));
        g.drawText (failed ? "fehlt: " + name : name, rest.withTrimmedLeft (12).withTrimmedRight (6), juce::Justification::centredLeft, true);
    }

    void mouseEnter (const juce::MouseEvent&) override  { repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { repaint(); }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! getLocalBounds().contains (e.getPosition()))
            return;

        if (e.mods.isPopupMenu())
            showInsertMenu (stage, stage.session, stage.engine, stage.rack, stage.trackID, id);
        else if (e.x < 30)
            switchInsert (stage.session, stage.rack, stage.trackID, id);
        else
            stage.rack.open (id);
    }

    MixStage& stage;
    juce::int64 id = 0;
    juce::String name;
    juce::Path sign;
    bool bypass = false, failed = false;
};

//==============================================================================
MixStage::MixStage (Session& s, PlaybackEngine& e, PluginRack& r)  : session (s), engine (e), rack (r), field (s, e)
{
    field.onSelect = [this] (juce::int64 id) { if (onSelect) onSelect (id); };
    field.getRoom = [this] (const Track& track) { return getRoom (track); };
    field.onRoom = [this] (juce::int64 id, float percent) { setRoom (id, percent); };

    name.setFont (juce::FontOptions (24.0f, juce::Font::bold));
    name.setMinimumHorizontalScale (0.7f);
    volumeLabel.setText ("Pegel", juce::dontSendNotification);
    panLabel.setText ("Pan", juce::dontSendNotification);
    roomLabel.setText ("Hall", juce::dontSendNotification);
    pluginLabel.setText ("Plugins", juce::dontSendNotification);
    pluginLabel.setFont (juce::FontOptions (16.0f, juce::Font::bold));

    volume.setRange (-60.0, 6.0, 0.1);
    volume.setSkewFactorFromMidPoint (-12.0);
    volume.setDoubleClickReturnValue (true, 0.0);
    volume.textFromValueFunction = toDecibels;
    volume.valueFromTextFunction = [] (const juce::String& t) { return t.containsIgnoreCase ("aus") ? -60.0 : t.replaceCharacter (',', '.').getDoubleValue(); };
    volume.onValueChange = [this] { editTrack ([this] (Track& t) { t.volume = (float) volume.getValue(); }, "volume"); };
    pan.setRange (-1.0, 1.0, 0.01);
    pan.setDoubleClickReturnValue (true, 0.0);
    pan.textFromValueFunction = toSide;
    pan.valueFromTextFunction = [] (const juce::String& t) { const double v = t.retainCharacters ("0123456789.,").replaceCharacter (',', '.').getDoubleValue() * 0.01; return t.trimStart().startsWithIgnoreCase ("l") || t.contains ("-") ? -v : v; };
    pan.onValueChange = [this] { editTrack ([this] (Track& t) { t.pan = (float) pan.getValue(); }, "pan"); };
    room.setRange (0.0, 100.0, 1.0);
    room.setTextValueSuffix (" %");
    room.setDoubleClickReturnValue (true, 0.0);
    room.setTooltip (utf8 ("Send-Pegel zur Effektspur mit Hall. Fehlt sie, wird sie angelegt"));
    room.onValueChange = [this] { setRoom (trackID, (float) room.getValue()); };

    for (auto* slider : { &volume, &pan, &room })
    {
        slider->setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 24);
        slider->setScrollWheelEnabled (false);
        slider->setWantsKeyboardFocus (false);
        slider->onDragStart = slider->onDragEnd = [this] { session.finishGesture(); };
        slider->updateText();
    }

    Stage::setUp (mute, "Stumm", {}, [this] { editTrack ([] (Track& t) { t.mute = ! t.mute; }); });
    Stage::setUp (solo, "Solo", {}, [this] { editTrack ([] (Track& t) { t.solo = ! t.solo; }); });
    Stage::setUp (automation, "Automation", "Automation anzeigen und bearbeiten", [this] { if (onAutomation) onAutomation (trackID, automation); });
    Stage::setUp (master, "Master", "Kanal des Masters anzeigen", [this] { setSelected (Song::masterID); });
    Stage::setUp (addPlugin, "+ Plugin", utf8 ("Plugin hinzufügen"), [this] { if (trackID != 0) showPluginMenu (addPlugin, rack, trackID); });

    for (auto* button : { &mute, &solo, &master })
    {
        button->setColour (juce::TextButton::buttonOnColourId, Colours::accent);
        button->setColour (juce::TextButton::textColourOnId, Colours::onAccent);
    }

    mixLabel.setText ("Mix", juce::dontSendNotification);
    mixLabel.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    addAndMakeVisible (mixLabel);

    for (int i = 0; i < Song::numMixes; ++i)
    {
        auto& button = mixes[(size_t) i];
        Stage::setUp (button, juce::String::charToString ((juce::juce_wchar) ('A' + i)), {}, [this, i] { session.useMix (i); });
        button.onMenu = [this, i] { showMixMenu (i); };
        button.setColour (juce::TextButton::buttonOnColourId, Colours::accent);
        button.setColour (juce::TextButton::textColourOnId, Colours::onAccent);
        addAndMakeVisible (button);
    }

    viewport.setViewedComponent (&list, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (8);
    list.setInterceptsMouseClicks (false, true);

    for (auto* component : std::initializer_list<juce::Component*> { &field, &reference, &name, &volumeLabel, &panLabel, &roomLabel, &pluginLabel, &volume, &pan, &room, &mute, &solo, &automation, &master, &addPlugin, &viewport })
        addAndMakeVisible (component);

    session.addChangeListener (this);
    refresh();
}

MixStage::~MixStage()       { session.removeChangeListener (this); }

void MixStage::setSelected (juce::int64 id)
{
    trackID = id;
    refresh();
}

void MixStage::editTrack (const std::function<void (Track&)>& change, const juce::String& mergeKey)
{
    if (mergeKey.isEmpty())
        session.finishGesture();

    // With a key even while recording, like in the mixer
    session.edit ([&] (Song& song) { if (auto* track = song.findTrack (trackID)) change (*track); }, (mergeKey.isEmpty() ? juce::String ("switch") : mergeKey) + juce::String (trackID));

    if (mergeKey.isEmpty())
        session.finishGesture();
}

void MixStage::showMixMenu (int index)
{
    const auto& song = session.getSong();
    const auto getName = [] (int i) { return "Mix " + juce::String::charToString ((juce::juce_wchar) ('A' + i)); };
    const bool isOther = index != song.mix && ! session.isRecording(), used = song.mixes[(size_t) index].used;
    juce::PopupMenu menu;
    menu.addSectionHeader (getName (index));
    menu.addItem (getName (song.mix) + " hierher kopieren", isOther, false, [this, index] { session.copyMixTo (index); });
    menu.addItem (utf8 ("Löschen"), isOther && used, false, [this, index] { session.edit ([index] (Song& s) { s.clearMix (index); }); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (mixes[(size_t) index]).withDeletionCheck (*this));
}

juce::int64 MixStage::findReverb() const
{
    for (const auto& track : session.getSong().tracks)
        if (track.role == Track::Role::effect)
            for (const auto& insert : track.inserts)
                if (insert.plugin == "m4nu:hall" || insert.name.containsIgnoreCase ("hall") || insert.name.containsIgnoreCase ("reverb"))
                    return track.id;

    return 0;
}

float MixStage::getRoom (const Track& track) const
{
    const auto reverb = findReverb();

    for (const auto& send : track.sends)
        if (send.target == reverb && reverb != 0 && send.level > Song::silentDb)
            return juce::jlimit (0.0f, 100.0f, juce::Decibels::decibelsToGain (send.level) * 100.0f);

    return 0.0f;
}

void MixStage::setRoom (juce::int64 id, float percent)
{
    const auto* track = session.getSong().findTrack (id);

    if (track == nullptr || track->role == Track::Role::effect || track->role == Track::Role::master)
        return;

    auto reverb = findReverb();

    if (reverb == 0)
    {
        if (percent <= 0.0f || session.isRecording())
            return;

        reverb = rack.addEffectTrack ("m4nu:hall", "Hall");
    }

    const float level = percent < 0.5f ? Song::silentDb : juce::Decibels::gainToDecibels (percent * 0.01f, Song::silentDb);
    session.edit ([=] (Song& song)
    {
        if (auto* t = song.findTrack (id))
        {
            if (auto* send = t->findSend (reverb))
                send->level = level;
            else if (percent > 0.0f)
                t->sends.push_back ({ reverb, level, {} });
        }
    }, "room" + juce::String (id));
}

void MixStage::refresh()
{
    const auto& song = session.getSong();

    if (song.findTrack (trackID) == nullptr)
        trackID = song.tracks.empty() ? Song::masterID : song.tracks.front().id;

    const auto& track = *song.findTrack (trackID);
    const bool isMaster = trackID == Song::masterID, idle = ! session.isRecording();
    const auto reverb = findReverb();
    name.setText (track.name, juce::dontSendNotification);

    if (track.volumeCurve.isEmpty())
        volume.setValue (track.volume, juce::dontSendNotification);

    if (track.panCurve.isEmpty())
        pan.setValue (track.pan, juce::dontSendNotification);

    volume.setEnabled (track.volumeCurve.isEmpty());
    pan.setEnabled (track.panCurve.isEmpty());
    room.setValue (getRoom (track), juce::dontSendNotification);
    const bool hasRoom = ! isMaster && track.role != Track::Role::effect;
    const bool automated = std::any_of (track.sends.begin(), track.sends.end(), [&] (const auto& s) { return s.target == reverb && ! s.automation.isEmpty(); });
    room.setVisible (hasRoom);
    room.setEnabled (! automated);
    roomLabel.setVisible (hasRoom);
    mute.setToggleState (track.mute, juce::dontSendNotification);
    solo.setToggleState (track.solo, juce::dontSendNotification);
    solo.setVisible (! isMaster);
    master.setToggleState (isMaster, juce::dontSendNotification);

    for (int i = 0; i < Song::numMixes; ++i)
    {
        auto& button = mixes[(size_t) i];
        const bool used = song.mixes[(size_t) i].used || i == song.mix;
        button.setToggleState (i == song.mix, juce::dontSendNotification);
        button.setEnabled (idle);
        button.setColour (juce::TextButton::textColourOffId, used ? Colours::text : Colours::dim);
        button.setTooltip (used ? utf8 ("Pegel, Pan, Stumm, Sends und Plugin-Einstellungen dieses Mix. Rechtsklick: kopieren, löschen")
                                : utf8 ("Unbenutzt. Beginnt als Kopie des aktuellen Mix"));
    }

    addPlugin.setEnabled (idle);

    while (plugins.size() > track.inserts.size())
        plugins.pop_back();

    while (plugins.size() < track.inserts.size())
        list.addAndMakeVisible (*plugins.emplace_back (std::make_unique<PluginRow> (*this)));

    for (size_t i = 0; i < plugins.size(); ++i)
    {
        const auto& insert = track.inserts[i];
        const auto slot = engine.getPlugins().find (insert.id);
        const auto* source = insert.sidechain != 0 ? song.findTrack (insert.sidechain) : nullptr;
        auto& row = *plugins[i];
        row.id = insert.id;
        row.name = (source != nullptr ? source->name + utf8 (" → ") : juce::String()) + insert.name;
        row.sign = getSign (insert.name);
        row.bypass = insert.bypass || track.isFrozen();
        row.failed = slot != nullptr && slot->getProcessor() == nullptr;
        row.setTooltip (insert.name + utf8 (". Punkt: Bypass, Name: Plugin-Fenster, Rechtsklick: Menü"));
        row.repaint();
    }

    field.setSelected (trackID);
    resized();
    repaint();
}

void MixStage::update()
{
    field.update();
    reference.update();
    meter.update (engine.getTrackPeak (trackID, 0), engine.getTrackPeak (trackID, 1));
    repaint (meterArea);

    if (const auto* track = session.getSong().findTrack (trackID))
    {
        const auto [shownVolume, shownPan] = engine.getShownLevels (trackID);

        if (! track->volumeCurve.isEmpty())
            volume.setValue (shownVolume, juce::dontSendNotification);

        if (! track->panCurve.isEmpty())
            pan.setValue (shownPan, juce::dontSendNotification);
    }
}

void MixStage::paint (juce::Graphics& g)
{
    meter.paint (g, meterArea);

    if (plugins.empty())
    {
        g.setColour (Colours::dim);
        g.setFont (juce::FontOptions (14.0f));
        g.drawText ("Keine Plugins", viewport.getBounds().withHeight (24), juce::Justification::centredLeft);
    }
}

void MixStage::resized()
{
    auto area = getLocalBounds();
    auto channel = area.removeFromRight (juce::jlimit (300, 380, area.getWidth() * 28 / 100));
    area.removeFromRight (20);
    reference.setBounds (area.removeFromBottom (reference.getIdealHeight()));
    area.removeFromBottom (8);
    auto mixRow = area.removeFromTop (28);
    mixLabel.setBounds (mixRow.removeFromLeft (44));

    for (auto& button : mixes)
        button.setBounds (mixRow.removeFromLeft (36).withTrimmedRight (4));

    area.removeFromTop (8);
    field.setBounds (area);

    auto top = channel.removeFromTop (34);
    master.setBounds (top.removeFromRight (70));
    top.removeFromRight (6);
    name.setBounds (top);
    channel.removeFromTop (4);
    meterArea = channel.removeFromTop (12);
    channel.removeFromTop (8);

    auto buttons = channel.removeFromTop (28);
    mute.setBounds (buttons.removeFromLeft (70));
    buttons.removeFromLeft (5);

    if (solo.isVisible())
    {
        solo.setBounds (buttons.removeFromLeft (60));
        buttons.removeFromLeft (5);
    }

    automation.setBounds (buttons.removeFromLeft (100));
    channel.removeFromTop (8);

    for (const auto& [label, slider] : std::initializer_list<std::pair<juce::Label*, juce::Slider*>> { { &volumeLabel, &volume }, { &panLabel, &pan }, { &roomLabel, &room } })
        if (slider->isVisible())
        {
            auto row = channel.removeFromTop (30);
            label->setBounds (row.removeFromLeft (52));
            slider->setBounds (row.reduced (0, 2));
        }

    channel.removeFromTop (6);
    auto head = channel.removeFromTop (28);
    addPlugin.setBounds (head.removeFromRight (84));
    pluginLabel.setBounds (head);
    channel.removeFromTop (6);
    viewport.setBounds (channel);

    constexpr int rowHeight = 47;
    const int height = (int) plugins.size() * rowHeight;
    list.setSize (channel.getWidth() - (height > channel.getHeight() ? 10 : 0), height);

    for (size_t i = 0; i < plugins.size(); ++i)
        plugins[i]->setBounds (0, (int) i * rowHeight, list.getWidth(), rowHeight);
}
