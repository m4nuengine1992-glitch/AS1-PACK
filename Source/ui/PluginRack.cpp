#include "PluginRack.h"
#include "PluginEditors.h"
#include "SteadyWindow.h"
#include "WindowManager.h"

struct PluginRack::Window final : public juce::DocumentWindow
{
    Window (PluginRack& r, juce::int64 id, const juce::String& title, juce::AudioProcessor& processor, bool isOnBoard)
        : DocumentWindow (title, Colours::panel, closeButton), rack (r), insertID (id)
    {
        // Its own title bar: that of Windows is white and does not know the shape a plugin wants to keep.
        setTitleBarHeight (26);
        setTitleBarTextCentred (false);
        editor = PluginEditors::make (processor);
        setResizable (editor->isResizable(), false);
        setContentOwned (isOnBoard ? PluginEditors::fit (editor) : editor, true);
        setConstrainer (&constrainer);

        const int step = (int) (rack.windows.size() % 6) * 28;
        const auto screen = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        const auto area = screen != nullptr ? screen->userBounds.toNearestInt() : juce::Rectangle<int> (0, 0, 1280, 720);
        const auto proposed = area.withSizeKeepingCentre (getWidth(), getHeight()).translated (step, step);
        setBounds (WindowManager::clampToDisplays (proposed, juce::jmin (getWidth(), 200), juce::jmin (getHeight(), 120)));
        setAlwaysOnTop (true); // in front of the main window
        SteadyWindow::show (*this);
    }

    ~Window() override
    {
        SteadyWindow::hide (*this);
        setConstrainer (nullptr);
        PluginEditors::tellClosing (*editor);
        clearContentComponent();
    }

    void childBoundsChanged (juce::Component* child) override
    {
        const juce::ScopedValueSetter<juce::Rectangle<int>> wanted (constrainer.wanted, child != nullptr && child == getContentComponent() ? child->getLocalBounds() : juce::Rectangle<int>());
        DocumentWindow::childBoundsChanged (child);
    }

    void closeButtonPressed() override
    {
        // Deleting the window from inside its own call would pull the floor away.
        juce::MessageManager::callAsync ([&r = rack, id = insertID, safe = juce::Component::SafePointer<Window> (this)]
        {
            if (safe != nullptr)
                r.close (id);
        });
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        return (rack.onKey && rack.onKey (key)) || DocumentWindow::keyPressed (key);
    }

    bool keyStateChanged (bool isDown) override
    {
        if (rack.onKeyState)
            rack.onKeyState();

        return DocumentWindow::keyStateChanged (isDown);
    }

    /** Holds the window to the limits and the shape of the plugin in it. */
    struct Constrainer final : public juce::BorderedComponentBoundsConstrainer
    {
        explicit Constrainer (Window& w) : window (w) {}

        juce::AudioProcessorEditor* getEditor() const                           { return window.getContentComponent() != nullptr ? window.editor : nullptr; }
        juce::ComponentBoundsConstrainer* getWrappedConstrainer() const override { auto* e = getEditor(); return e != nullptr ? e->getConstrainer() : nullptr; }
        juce::BorderSize<int> getAdditionalBorder() const override              { return window.getContentComponentBorder(); }

        void checkBounds (juce::Rectangle<int>& bounds, const juce::Rectangle<int>& previous, const juce::Rectangle<int>& limits, bool top, bool left, bool bottom, bool right) override
        {
            if (! wanted.isEmpty()) // the plugin itself asked for this size
                bounds = getAdditionalBorder().addedTo (wanted).withPosition (previous.getPosition());
            else if (auto* e = getEditor(); e != nullptr && ! e->isResizable())
                bounds = previous.withPosition (bounds.getPosition());
            else
                BorderedComponentBoundsConstrainer::checkBounds (bounds, previous, limits, top, left, bottom, right);
        }

        Window& window;
        juce::Rectangle<int> wanted;
    };

    PluginRack& rack;
    const juce::int64 insertID;
    juce::AudioProcessorEditor* editor = nullptr;   // lives in the content
    Constrainer constrainer { *this };
};

//==============================================================================
PluginRack::PluginRack (Session& s, PlaybackEngine& e, PluginLibrary& l)  : session (s), engine (e), library (l)
{
    engine.getPlugins().onRelease = [this] (juce::int64 insertID) { close (insertID); };
}

PluginRack::~PluginRack()
{
    engine.getPlugins().onRelease = nullptr;
}

void PluginRack::close (juce::int64 insertID)
{
    const auto window = windows.find (insertID);

    if (window == windows.end())
        return;

    // What belongs to a crashed plugin is only hidden. Taking it apart could be the next crash.
    if (const auto slot = engine.getPlugins().find (insertID); slot != nullptr && slot->hasCrashed())
    {
        window->second->setVisible (false);
        window->second.release();
    }

    windows.erase (window);
}

void PluginRack::tellCrashed()
{
    juce::StringArray names;

    for (const auto id : engine.getPlugins().takeCrashed())
    {
        close (id);
        names.add (getTitle (id));
    }

    if (! names.isEmpty() && onProblem)
        onProblem (utf8 ("Plugin abgestürzt und abgeschaltet: ") + names.joinIntoString (", ")
                   + utf8 (".\n\nDie Spur läuft ohne das Plugin weiter. Projekt speichern und AS1 PAC neu starten. Danach wird das Plugin mit den letzten bekannten Einstellungen geladen."));
}

juce::String PluginRack::getTitle (juce::int64 insertID) const
{
    juce::String title;
    session.getSong().forEachChannel ([&] (const Track& track)
    {
        for (const auto& insert : track.inserts)
            if (insert.id == insertID)
                title = insert.name + " - " + track.name;
    });
    return title;
}

void PluginRack::update()
{
    // On top of our own window, but not of other programs or file dialogs. A menu that is open must not change
    // this: the window it belongs to would be made anew under it.
    const bool inFront = juce::Process::isForegroundProcess() && ! dialogOpen;

    for (auto& [id, window] : windows)
        if (window->isAlwaysOnTop() != inFront)
            window->setAlwaysOnTop (inFront);
}

//==============================================================================
void PluginRack::addToMenu (juce::PopupMenu& menu, bool instruments, std::function<void (const PluginLibrary::Entry&)> chosen)
{
    std::map<juce::String, juce::PopupMenu> makers;

    for (const auto& entry : library.getEntries())
    {
        const bool installed = entry.maker.isNotEmpty() && ! entry.isOwn;

        if (entry.isInstrument != instruments || (installed && ! showsInstalled))
            continue;

        (installed ? makers[entry.maker] : menu).addItem (entry.getMenuText(), [chosen, entry] { chosen (entry); });
    }

    // What else is installed on the computer does not belong to the DAW. It only shows if asked for.
    if (! showsInstalled)
        return;

    juce::PopupMenu external;

    for (const auto& [maker, plugins] : makers)
        external.addSubMenu (maker, plugins);

    if (! makers.empty())
        external.addSeparator();

    addSearchToMenu (external);
    menu.addSeparator();
    menu.addSubMenu ("Installierte VST3-Plugins", external);
}

void PluginRack::addSearchToMenu (juce::PopupMenu& menu)
{
    if (library.isSearching())
        menu.addItem ("Suche " + library.getSearchStatus(), false, false, nullptr);
    else
        menu.addItem (library.wasSearched() ? "VST3-Plugins neu suchen" : "VST3-Plugins suchen", [this] { library.search(); });

    addFailedToMenu (menu, false);
}

void PluginRack::addFailedToMenu (juce::PopupMenu& menu, bool onlyOwn)
{
    if (const auto failed = library.getFailedFiles (onlyOwn); ! failed.isEmpty())
        menu.addItem (juce::String (failed.size()) + " nicht ladbar...", [this, failed]
        {
            if (onProblem)
                onProblem (utf8 ("Folgende Dateien konnten nicht geladen werden oder sind nicht mit dieser Version kompatibel (") + (sizeof (void*) == 8 ? "64" : "32")
                           + " Bit):\n\n" + failed.joinIntoString ("\n"));
        });
}

Insert PluginRack::makeInsert (const PluginLibrary::Entry& entry, Song& song)
{
    Insert insert;
    insert.id = song.nextID++;
    insert.plugin = entry.plugin;
    insert.name = entry.name;
    return insert;
}

void PluginRack::whenShown (const PluginLibrary::Entry& entry, std::function<void()> load)
{
    if (entry.maker.isEmpty() || onBusy == nullptr)
    {
        load();
        return;
    }

    // Big ones take ten seconds and more, and nothing moves meanwhile. Say so first, then load.
    onBusy (entry.name + utf8 (" wird geladen. Der erste Start kann bis zu 15 Sekunden dauern."));
    juce::Timer::callAfterDelay (80, [load, alive = std::weak_ptr<int> (lifetime), this]
    {
        if (alive.expired())
            return;

        load();
        onBusy ({});
    });
}

void PluginRack::add (juce::int64 trackID, const PluginLibrary::Entry& entry)
{
    whenShown (entry, [this, trackID, entry] { addNow (trackID, entry); });
}

void PluginRack::addInstrumentTrack (const PluginLibrary::Entry& entry, std::function<void (juce::int64)> done)
{
    whenShown (entry, [this, entry, done]
    {
        if (const auto made = addInstrumentTrackNow (entry); made != 0)
            done (made);
    });
}

void PluginRack::replaceInstrument (juce::int64 trackID, const PluginLibrary::Entry& entry)
{
    whenShown (entry, [this, trackID, entry] { replaceInstrumentNow (trackID, entry); });
}

void PluginRack::replaceInstrumentNow (juce::int64 trackID, const PluginLibrary::Entry& entry)
{
    if (library.isBlocked (entry.plugin))
        library.allow();

    juce::int64 made = 0;
    juce::MouseCursor::showWaitCursor();
    session.finishGesture();
    session.edit ([&] (Song& song)
    {
        Instrument instrument;
        instrument.type = Instrument::Type::plugin;
        const auto insert = makeInsert (entry, song);
        made = insert.id;
        song.replaceInstrument (trackID, instrument, entry.name, &insert);
    });
    juce::MouseCursor::hideWaitCursor();

    if (! takeBackIfBroken (made, entry.name))
        open (made);
}

void PluginRack::addNow (juce::int64 trackID, const PluginLibrary::Entry& entry)
{
    if (library.isBlocked (entry.plugin))
        library.allow();

    juce::int64 made = 0;
    juce::MouseCursor::showWaitCursor();
    session.edit ([&] (Song& song)
    {
        if (auto* track = song.findTrack (trackID))
        {
            track->inserts.push_back (makeInsert (entry, song));
            made = track->inserts.back().id;
        }
    });
    juce::MouseCursor::hideWaitCursor();

    if (! takeBackIfBroken (made, entry.name))
        open (made);
}

juce::int64 PluginRack::addInstrumentTrackNow (const PluginLibrary::Entry& entry)
{
    if (library.isBlocked (entry.plugin))
        library.allow();

    juce::int64 made = 0, insert = 0;
    juce::MouseCursor::showWaitCursor();
    session.edit ([&] (Song& song)
    {
        for (auto& track : song.tracks)
            track.armed = false;

        auto& track = song.addTrack (entry.name);
        track.instrument.type = Instrument::Type::plugin;
        track.inputLeft = -1;
        track.inputRight = -1;
        track.armed = true;
        track.volume = -6.0f;
        track.inserts.push_back (makeInsert (entry, song));
        insert = track.inserts.back().id;
        made = track.id;
    });
    juce::MouseCursor::hideWaitCursor();

    if (takeBackIfBroken (insert, entry.name))
        return 0;

    open (insert);
    return made;
}

bool PluginRack::takeBackIfBroken (juce::int64 insertID, const juce::String& name)
{
    const auto slot = engine.getPlugins().find (insertID);

    if (slot == nullptr || slot->getProcessor() != nullptr || ! library.isExternalAllowed())
        return false;

    const auto error = slot->getError();
    session.undo();

    if (onProblem)
        onProblem (name + utf8 (" konnte nicht geladen werden und wurde von der Spur entfernt.\n\n") + error);

    return true;
}

juce::int64 PluginRack::addEffectTrack (const juce::String& plugin, const juce::String& name)
{
    juce::int64 made = 0;
    session.edit ([&] (Song& song)
    {
        auto& track = song.addTrack (name, Track::Role::effect);

        if (plugin.isNotEmpty())
            track.inserts.push_back (makeInsert ({ name, {}, {}, plugin, false }, song));

        made = track.id;
    });
    return made;
}

void PluginRack::open (juce::int64 insertID)
{
    if (const auto existing = windows.find (insertID); existing != windows.end())
    {
        existing->second->toFront (true);
        return;
    }

    const auto slot = engine.getPlugins().find (insertID);

    if (slot == nullptr)
    {
        for (const auto& track : session.getSong().tracks)
            if (track.isFrozen() && std::any_of (track.inserts.begin(), track.inserts.end(), [=] (const auto& insert) { return insert.id == insertID; }) && onProblem)
                onProblem (utf8 ("Die Spur ist eingefroren, ihre Plugins sind entladen.\n\nZum Reaktivieren im Spurkopf auf \"Eingefroren\" klicken."));

        return;
    }

    const auto title = getTitle (insertID);

    juce::String plugin;
    session.getSong().forEachChannel ([&] (const Track& track)
    {
        for (const auto& insert : track.inserts)
            if (insert.id == insertID)
                plugin = insert.plugin;
    });

    if (slot->getProcessor() != nullptr)
    {
        windows[insertID] = std::make_unique<Window> (*this, insertID, title, *slot->getProcessor(), plugin.startsWith ("m4nu:"));
        return;
    }

    if (! library.isExternalAllowed() || library.isBlocked (plugin))
    {
        library.setExternalAllowed (true);
        library.allow();
        engine.retryPlugins();
        session.markAsChanged();

        if (const auto retried = engine.getPlugins().find (insertID); retried != nullptr && retried->getProcessor() != nullptr)
        {
            open (insertID);
            return;
        }
    }

    if (onProblem)
        onProblem (title + utf8 (" konnte nicht geladen werden.\n\n") + slot->getError() + utf8 ("\n\nDie Einstellungen bleiben im Projekt gespeichert."));
}
