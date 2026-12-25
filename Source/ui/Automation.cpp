#include "Automation.h"

namespace
{
using Kind = CurveID::Kind;

const juce::NormalisableRange<float>& getVolumeRange()
{
    static const auto range = []
    {
        juce::NormalisableRange<float> r (Song::silentDb, 6.0f);
        r.setSkewForCentre (-12.0f); // like the faders
        return r;
    }();
    return range;
}

juce::String getParameterName (const juce::AudioProcessorParameter& parameter)
{
    const auto name = parameter.getName (64);
    return name.isEmpty() ? "Regler " + juce::String (parameter.getParameterIndex() + 1) : name;
}
}

CurveDisplay::CurveDisplay (const Song& song, PlaybackEngine& engine, juce::int64 trackID, const CurveID& curve)  : id (curve)
{
    const auto* track = song.findTrack (trackID);

    if (track == nullptr)
        return;

    if (id.kind == Kind::volume)
    {
        name = utf8 ("Lautstärke");
        fallback = track->volume;
    }
    else if (id.kind == Kind::pan)
    {
        name = "Pan";
        fallback = track->pan;
    }
    else if (id.kind == Kind::send)
    {
        const auto* target = song.findTrack (id.target);
        name = "Send " + (target != nullptr ? target->name : juce::String());

        for (const auto& send : track->sends)
            if (send.target == id.target)
                fallback = send.level;
    }
    else if (id.kind == Kind::wheel)
    {
        name = utf8 (id.target == bendWheel ? "Pitchbend" : id.target == modulationWheel ? "Modulation" : "Aftertouch");
    }
    else if (id.kind == Kind::parameter)
    {
        slot = engine.getPlugins().find (id.target);

        for (const auto& insert : track->inserts)
        {
            if (insert.id != id.target)
                continue;

            name = insert.name;

            for (const auto& automated : insert.automation)
                if (automated.key == id.parameter)
                    name = insert.name + ": " + automated.name;
        }

        if (slot != nullptr && slot->getProcessor() != nullptr)
            parameter = slot->findParameter (id.parameter);

        if (parameter != nullptr)
        {
            name = name.upToFirstOccurrenceOf (": ", false, false) + ": " + getParameterName (*parameter);
            fallback = parameter->getValue();
        }
    }
}

float CurveDisplay::toHeight (float value) const
{
    if (id.kind == Kind::volume || id.kind == Kind::send)
        return getVolumeRange().convertTo0to1 (juce::jlimit (Song::silentDb, 6.0f, value));

    return juce::jlimit (0.0f, 1.0f, id.kind == Kind::pan || isBend() ? (value + 1.0f) * 0.5f : value);
}

float CurveDisplay::fromHeight (float height) const
{
    height = juce::jlimit (0.0f, 1.0f, height);

    if (id.kind == Kind::volume || id.kind == Kind::send)
        return std::round (getVolumeRange().convertFrom0to1 (height) * 10.0f) * 0.1f;

    if (id.kind == Kind::pan || isBend())
        return std::abs (height - 0.5f) < 0.03f ? 0.0f : height * 2.0f - 1.0f; // the middle is easy to hit

    return height;
}

juce::String CurveDisplay::toText (float value) const
{
    if (id.kind == Kind::volume || id.kind == Kind::send)
        return value <= Song::silentDb ? juce::String ("aus") : juce::String (value, 1).replaceCharacter ('.', ',') + " dB";

    const auto percent = juce::String (juce::roundToInt (std::abs (value) * 100.0f));

    if (id.kind == Kind::pan)
        return percent == "0" ? juce::String ("Mitte") : (value < 0.0f ? "L " : "R ") + percent;

    if (isBend()) // that is how far the built-in sounds go
        return (value > 0.0f ? "+" : "") + juce::String (value * 2.0f, 2).replaceCharacter ('.', ',') + " HT";

    if (parameter == nullptr)
        return percent + " %";

    const auto text = parameter->getText (value, 32), unit = parameter->getLabel();
    return unit.isEmpty() || text.endsWith (unit) ? text : text + " " + unit;
}

//==============================================================================
void showAutomationMenu (Session& session, PlaybackEngine& engine, juce::int64 trackID, const CurveID& shown, juce::Component& target,
                         std::function<void (const CurveID&)> chosen)
{
    const auto* track = session.getSong().findTrack (trackID);

    if (track == nullptr)
        return;

    const auto add = [&] (juce::PopupMenu& menu, const CurveID& id, const juce::String& text)
    {
        const auto* curve = track->findCurve (id);
        menu.addItem (text + (curve != nullptr && ! curve->isEmpty() ? utf8 ("  •") : juce::String()), true, id == shown, [chosen, id] { chosen (id); });
    };

    juce::PopupMenu menu;

    if (shown.kind != Kind::none)
    {
        const auto* curve = track->findCurve (shown);
        menu.addItem ("Ausblenden", [chosen] { chosen ({}); });
        menu.addItem (utf8 ("Diese Linie löschen"), curve != nullptr && ! curve->isEmpty() && ! session.isRecording(), false, [&session, trackID, shown]
        {
            session.edit ([&] (Song& song)
            {
                auto* t = song.findTrack (trackID);

                if (t == nullptr)
                    return;

                if (auto* insert = shown.kind == Kind::parameter ? t->findInsert (shown.target) : nullptr)
                    std::erase_if (insert->automation, [&] (const auto& p) { return p.key == shown.parameter; });
                else if (auto* line = t->getCurve (shown))
                    line->points.clear();
            });
        });
        menu.addSeparator();
    }

    // The knob somebody just turned is most likely the one that is meant.
    const auto [touchedInsert, touchedKey] = engine.getPlugins().getLastTouched();

    for (const auto& insert : track->inserts)
        if (insert.id == touchedInsert && touchedKey.isNotEmpty())
        {
            const CurveID id { Kind::parameter, touchedInsert, touchedKey };
            add (menu, id, "Zuletzt bewegt: " + CurveDisplay (session.getSong(), engine, trackID, id).name);
            menu.addSeparator();
        }

    add (menu, { Kind::volume, 0, {} }, utf8 ("Lautstärke"));
    add (menu, { Kind::pan, 0, {} }, "Pan");

    if (track->hasWheels())
        for (const auto wheel : { bendWheel, modulationWheel, pressureWheel })
        {
            const CurveID id { Kind::wheel, wheel, {} };
            add (menu, id, CurveDisplay (session.getSong(), engine, trackID, id).name);
        }

    for (const auto& send : track->sends)
    {
        const CurveID id { Kind::send, send.target, {} };
        add (menu, id, CurveDisplay (session.getSong(), engine, trackID, id).name);
    }

    for (const auto& insert : track->inserts)
    {
        const auto slot = engine.getPlugins().find (insert.id);

        if (slot == nullptr || slot->getProcessor() == nullptr)
            continue;

        std::vector<juce::AudioProcessorParameter*> usable;

        for (auto* parameter : slot->getProcessor()->getParameters())
            if (parameter->isAutomatable())
                usable.push_back (parameter);

        // Some plugins have thousands. Nobody finds anything in one long list.
        constexpr size_t perPage = 40;
        juce::PopupMenu all;

        for (size_t from = 0; from < usable.size(); from += perPage)
        {
            const auto to = std::min (usable.size(), from + perPage);
            juce::PopupMenu page;

            for (size_t i = from; i < to; ++i)
                add (usable.size() > perPage ? page : all, { Kind::parameter, insert.id, PluginHost::Slot::getKey (*usable[i]) }, getParameterName (*usable[i]));

            if (usable.size() > perPage)
                all.addSubMenu (juce::String ((int) from + 1) + " bis " + juce::String ((int) to) + ": " + getParameterName (*usable[from]), page);
        }

        menu.addSubMenu (insert.name, all, ! usable.empty());
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target).withDeletionCheck (target));
}
