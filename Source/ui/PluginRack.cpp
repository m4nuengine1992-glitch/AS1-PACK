#include "PluginRack.h"
#include "PluginEditors.h"

namespace
{
constexpr int titleHeight = 26;
constexpr int borderSize = 1;
constexpr int resizeGrip = 12;
}

struct PluginRack::Window final : public juce::Component
{
    Window (PluginRack& r, juce::int64 id, const juce::String& windowTitle, juce::AudioProcessor& processor, bool isOnBoard)
        : rack (r), insertID (id), title (windowTitle)
    {
        setWantsKeyboardFocus (true);
        editor = PluginEditors::make (processor);
        resizable = editor->isResizable();
        content.reset ((isOnBoard || resizable) ? PluginEditors::fit (editor) : editor);
        addAndMakeVisible (*content);

        closeButton.onClose = [this]
        {
            juce::MessageManager::callAsync ([&r = rack, id = insertID, safe = juce::Component::SafePointer<Window> (this)]
            {
                if (safe != nullptr)
                    r.close (id);
            });
        };
        addAndMakeVisible (closeButton);

        if (auto* parent = rack.host)
            parent->addAndMakeVisible (*this);

        const int contentW = juce::jmax (160, content->getWidth());
        const int contentH = juce::jmax (80, content->getHeight());
        const int w = contentW + borderSize * 2;
        const int h = contentH + titleHeight + borderSize;

        const auto area = hostArea();
        const int step = (int) (rack.windows.size() % 6) * 28;
        const int x = area.getX() + juce::jmax (0, (area.getWidth() - w) / 2) + step;
        const int y = area.getY() + juce::jmax (0, (area.getHeight() - h) / 2) + step;

        setBounds (x, y, w, h);
        clampToArea();
        toFront (true);
    }

    ~Window() override
    {
        if (editor != nullptr)
            PluginEditors::tellClosing (*editor);
        content.reset();
    }

    juce::Rectangle<int> hostArea() const
    {
        if (rack.areaSource != nullptr && ! rack.areaSource->getBounds().isEmpty())
            return rack.areaSource->getBounds();

        if (rack.host != nullptr && ! rack.host->getLocalBounds().isEmpty())
            return rack.host->getLocalBounds();

        return { 0, 0, 1280, 720 };
    }

    void clampToArea()
    {
        if (rack.host == nullptr)
            return;

        const auto area = hostArea();
        if (area.isEmpty())
            return;

        auto b = getBounds();
        b.setX (juce::jlimit (area.getX(), juce::jmax (area.getX(), area.getRight() - b.getWidth()), b.getX()));
        b.setY (juce::jlimit (area.getY(), juce::jmax (area.getY(), area.getBottom() - b.getHeight()), b.getY()));
        setBounds (b);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Colours::panel);

        auto header = getLocalBounds().removeFromTop (titleHeight);
        g.setColour (Colours::raised);
        g.fillRect (header);

        g.setColour (Colours::outline);
        g.drawRect (getLocalBounds(), borderSize);
        g.drawHorizontalLine (titleHeight - 1, 0.0f, (float) getWidth());

        g.setColour (Colours::text);
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (title, header.reduced (10, 0).withTrimmedRight (titleHeight), juce::Justification::centredLeft, true);

        if (resizable)
        {
            g.setColour (Colours::dim);
            const float r = (float) getWidth() - 3.0f;
            const float b = (float) getHeight() - 3.0f;
            g.drawLine (r - 7.0f, b, r, b - 7.0f, 1.2f);
            g.drawLine (r - 3.0f, b, r, b - 3.0f, 1.2f);
        }
    }

    void resized() override
    {
        closeButton.setBounds (getWidth() - titleHeight, 0, titleHeight, titleHeight);

        if (content != nullptr && ! updatingBounds)
        {
            const juce::ScopedValueSetter<bool> guard (updatingBounds, true);
            content->setBounds (borderSize, titleHeight,
                                juce::jmax (1, getWidth() - borderSize * 2),
                                juce::jmax (1, getHeight() - titleHeight - borderSize));
        }
    }

    void childBoundsChanged (juce::Component* child) override
    {
        if (updatingBounds || child == nullptr || child != content.get())
            return;

        const juce::ScopedValueSetter<bool> guard (updatingBounds, true);
        setSize (child->getWidth() + borderSize * 2, child->getHeight() + titleHeight + borderSize);
        clampToArea();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        toFront (true);

        if (resizable && e.x >= getWidth() - resizeGrip && e.y >= getHeight() - resizeGrip)
        {
            mode = Mode::Resize;
            dragStartBounds = getBounds();
            dragStartPos = e.getScreenPosition();
        }
        else if (e.y < titleHeight)
        {
            mode = Mode::Move;
            dragStartBounds = getBounds();
            dragStartPos = e.getScreenPosition();
        }
        else
        {
            mode = Mode::None;
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto delta = e.getScreenPosition() - dragStartPos;
        const auto area = hostArea();

        if (mode == Mode::Move)
        {
            auto b = dragStartBounds.translated (delta.x, delta.y);
            b.setX (juce::jlimit (area.getX(), juce::jmax (area.getX(), area.getRight() - b.getWidth()), b.getX()));
            b.setY (juce::jlimit (area.getY(), juce::jmax (area.getY(), area.getBottom() - b.getHeight()), b.getY()));
            setBounds (b);
        }
        else if (mode == Mode::Resize && resizable)
        {
            int newW = juce::jmax (160, dragStartBounds.getWidth() + delta.x);
            int newH = juce::jmax (100, dragStartBounds.getHeight() + delta.y);

            if (editor != nullptr)
            {
                if (auto* c = editor->getConstrainer())
                {
                    newW = juce::jlimit (c->getMinimumWidth() + borderSize * 2,
                                         c->getMaximumWidth() + borderSize * 2, newW);
                    newH = juce::jlimit (c->getMinimumHeight() + titleHeight + borderSize,
                                         c->getMaximumHeight() + titleHeight + borderSize, newH);
                }
            }

            if (! area.isEmpty())
            {
                newW = juce::jmin (newW, area.getRight() - dragStartBounds.getX());
                newH = juce::jmin (newH, area.getBottom() - dragStartBounds.getY());
            }

            setSize (juce::jmax (160, newW), juce::jmax (100, newH));
        }
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        mode = Mode::None;
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        if (resizable && e.x >= getWidth() - resizeGrip && e.y >= getHeight() - resizeGrip)
            setMouseCursor (juce::MouseCursor::BottomRightCornerResizeCursor);
        else
            setMouseCursor (juce::MouseCursor::NormalCursor);
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        return (rack.onKey && rack.onKey (key)) || Component::keyPressed (key);
    }

    bool keyStateChanged (bool isDown) override
    {
        if (rack.onKeyState)
            rack.onKeyState();

        return Component::keyStateChanged (isDown);
    }

    struct CloseButton final : public juce::Component
    {
        std::function<void()> onClose;
        bool hot = false;

        void paint (juce::Graphics& g) override
        {
            g.setColour (hot ? Colours::text : Colours::dim);
            const auto b = getLocalBounds().reduced (7).toFloat();
            g.drawLine (b.getX(), b.getY(), b.getRight(), b.getBottom(), 1.6f);
            g.drawLine (b.getRight(), b.getY(), b.getX(), b.getBottom(), 1.6f);
        }

        void mouseEnter (const juce::MouseEvent&) override { hot = true; repaint(); }
        void mouseExit (const juce::MouseEvent&) override  { hot = false; repaint(); }
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (getLocalBounds().contains (e.getPosition()) && onClose)
                onClose();
        }
    };

    enum class Mode { None, Move, Resize };

    PluginRack& rack;
    const juce::int64 insertID;
    juce::String title;
    juce::AudioProcessorEditor* editor = nullptr;   // owned via content
    std::unique_ptr<juce::Component> content;
    CloseButton closeButton;
    bool resizable = false;
    bool updatingBounds = false;
    Mode mode = Mode::None;
    juce::Rectangle<int> dragStartBounds;
    juce::Point<int> dragStartPos;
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

void PluginRack::setHost (juce::Component* hostComponent, juce::Component* areaComponent)
{
    host = hostComponent;
    areaSource = areaComponent;
}

void PluginRack::clampToHost()
{
    for (auto& [id, window] : windows)
        window->clampToArea();
}

void PluginRack::update()
{
    // Plugin windows are hosted inside the main window, so no OS-level z-order juggling is needed.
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
        song.replaceTrackInstrumentInRack (trackID, entry.name, instrument, entry.name, &insert);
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
        track.kind = entry.plugin == "m4nu:drumpad" ? Track::Kind::drum : Track::Kind::instrument;
        track.instrument.type = Instrument::Type::plugin;
        track.armed = true;
        track.volume = -6.0f;
        track.inserts.push_back (makeInsert (entry, song));
        insert = track.inserts.back().id;
        made = track.id;
        song.syncInstrumentRack();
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
