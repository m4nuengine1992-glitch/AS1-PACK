#include "PluginCheck.h"
#include "ui/PluginEditors.h"

#if JUCE_WINDOWS
 #include <windows.h>
#endif

namespace
{
constexpr double rate = 48000.0;

struct PlainWindow final : public juce::DocumentWindow
{
    explicit PlainWindow (const juce::String& name)  : DocumentWindow (name, juce::Colours::black, closeButton) {}
    void closeButtonPressed() override {}
};

/** What the window shows, including what the plugin draws with its own means. */
juce::Image capture (juce::Component& window)
{
   #if JUCE_WINDOWS
    auto* handle = static_cast<HWND> (window.getWindowHandle());
    RECT area {};
    GetWindowRect (handle, &area);
    const int width = area.right - area.left, height = area.bottom - area.top;

    if (width <= 0 || height <= 0)
        return {};

    juce::Image image (juce::Image::RGB, width, height, true);
    BITMAPINFO info {};
    info.bmiHeader.biSize = sizeof (BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    const auto screen = GetDC (nullptr);
    const auto memory = CreateCompatibleDC (screen);
    const auto bitmap = CreateDIBSection (screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    const auto old = SelectObject (memory, bitmap);
    PrintWindow (handle, memory, 2); // PW_RENDERFULLCONTENT
    GdiFlush();

    if (bits != nullptr)
    {
        const juce::Image::BitmapData data (image, juce::Image::BitmapData::writeOnly);
        const auto* pixel = static_cast<const juce::uint8*> (bits);

        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x, pixel += 4)
                data.setPixelColour (x, y, juce::Colour (pixel[2], pixel[1], pixel[0]));
    }

    SelectObject (memory, old);
    DeleteObject (bitmap);
    DeleteDC (memory);
    ReleaseDC (nullptr, screen);
    return image;
   #else
    return window.createComponentSnapshot (window.getLocalBounds());
   #endif
}

juce::String describe (const juce::Array<juce::AudioChannelSet>& buses)
{
    juce::StringArray names;

    for (const auto& bus : buses)
        names.add (bus.isDisabled() ? "-" : juce::String (bus.size()));

    return names.isEmpty() ? "0" : names.joinIntoString ("+");
}
}

std::unique_ptr<PluginCheck> PluginCheck::make (const juce::StringArray& arguments, std::function<void()> done)
{
    if (arguments.size() < 3 || arguments[0] != "--check-plugin")
        return nullptr;

   #if JUCE_WINDOWS
    SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX); // die quietly
   #endif

    return std::unique_ptr<PluginCheck> (new PluginCheck (juce::File (arguments[1]), juce::File (arguments[2]),
                                                          arguments.size() > 3 ? juce::File (arguments[3]) : juce::File(), std::move (done)));
}

PluginCheck::PluginCheck (juce::File plugin, juce::File r, juce::File p, std::function<void()> d)
    : report (std::move (r)), picture (std::move (p)), done (std::move (d))
{
    report.deleteFile();
    formats.addFormat (std::make_unique<juce::VST3PluginFormat>());
    write ("SUCHE " + plugin.getFullPathName());
    formats.getFormat (0)->findAllTypesForFile (found, plugin.getFullPathName());

    for (const auto* description : found)
        write ("GEFUNDEN " + description->name + ", " + description->manufacturerName + ", " + description->version
                 + (description->isInstrument ? ", Instrument" : ", Effekt"));

    startTimer (100);
}

PluginCheck::~PluginCheck() = default;

void PluginCheck::write (const juce::String& line)
{
    const auto now = (juce::int64) juce::Time::getMillisecondCounter();
    report.appendText (juce::String (now - lastWrite).paddedLeft (' ', 6) + " ms  " + line + "\n");
    lastWrite = now;
}

void PluginCheck::timerCallback()
{
    if (ticks == 0)
    {
        if (next >= found.size())
        {
            stopTimer();
            write ("ENDE");
            done();
            return;
        }

        ++ticks;
        start (*found[next]);
        return;
    }

    if (++ticks < 40) // time for its own timers, threads and drawing
        return;

    finish();
    ++next;
    ticks = 0;
}

void PluginCheck::start (const juce::PluginDescription& description)
{
    host.setFactory ([this, &description] (const Insert&, double r, int blockSize, juce::String& error)
    {
        write ("LADEN " + description.name);
        std::unique_ptr<juce::AudioProcessor> made = formats.createPluginInstance (description, r, blockSize, error);
        write (made != nullptr ? "GELADEN" : "FEHLER " + error);

        if (made != nullptr)
            write ("EIGENE BUSSE ein " + describe (made->getBusesLayout().inputBuses) + ", aus " + describe (made->getBusesLayout().outputBuses));

        return made;
    });

    Song song;
    auto& track = song.addTrack ("Test");
    Insert insert;
    insert.id = song.nextID++;
    insert.name = description.name;
    track.inserts.push_back (insert);
    host.prepare (rate);
    host.update (song);
    auto* processor = host.find (insert.id)->getProcessor();

    if (processor == nullptr)
        return;

    write ("BEREIT ein " + describe (processor->getBusesLayout().inputBuses) + ", aus " + describe (processor->getBusesLayout().outputBuses)
             + ", Latenz " + juce::String (processor->getLatencySamples()) + ", Regler " + juce::String (processor->getParameters().size()));
    play (false);

    write (juce::String ("FENSTER ") + (processor->hasEditor() ? "eigenes" : "keins"));
    window = std::make_unique<PlainWindow> (description.name); // some want one before they make their own
    window->setUsingNativeTitleBar (true);
    auto* editor = processor->createEditorAndMakeActive();

    if (editor == nullptr)
    {
        window.reset();
        write ("KEIN EIGENES FENSTER");
        return;
    }

    window->setContentOwned (editor, true);
    window->setTopLeftPosition (40, 60);
    window->setVisible (true);
    write ("OFFEN " + juce::String (editor->getWidth()) + " x " + juce::String (editor->getHeight()));
}

void PluginCheck::play (bool withNote)
{
    for (int id = 0; id < 10; ++id)
        if (const auto slot = host.find (id); slot != nullptr && slot->getProcessor() != nullptr)
        {
            DelayLine dry (juce::jmax (1, slot->getLatency()));
            std::array<std::vector<float>, 2> sound { std::vector<float> (PluginHost::blockSize), std::vector<float> (PluginHost::blockSize) };
            juce::Random random (1);
            float in = 0.0f, out = 0.0f;
            const bool isEffect = slot->getProcessor()->getMainBusNumInputChannels() > 0;

            for (int block = 0; block < 380; ++block) // two seconds
            {
                for (auto& channel : sound)
                    for (auto& value : channel)
                        in = juce::jmax (in, value = isEffect ? (random.nextFloat() - 0.5f) * 0.5f : 0.0f);

                juce::MidiBuffer midi;

                if (withNote && block == 10)
                    midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);

                if (withNote && block == 300)
                    midi.addEvent (juce::MidiMessage::noteOff (1, 60), 0);

                slot->process (sound[0].data(), sound[1].data(), PluginHost::blockSize, midi, &dry, slot->getLatency());

                if (block > 200)
                    for (const auto& channel : sound)
                        for (const float value : channel)
                            out = juce::jmax (out, std::abs (value));
            }

            write (juce::String (withNote ? "MIT NOTE" : "SPIELT") + " ein " + juce::String (in, 3) + ", aus " + juce::String (out, 3)
                     + (slot->getProcessor()->isSuspended() ? ", ANGEHALTEN" : ""));
        }
}

void PluginCheck::finish()
{
    if (window != nullptr)
    {
        write ("NACH 4 S " + juce::String (window->getContentComponent()->getWidth()) + " x " + juce::String (window->getContentComponent()->getHeight()));

        if (picture != juce::File())
        {
            const auto file = next == 0 ? picture : picture.getSiblingFile (picture.getFileNameWithoutExtension() + "-" + juce::String (next) + ".png");
            file.deleteFile();
            juce::FileOutputStream stream (file);

            if (const auto image = capture (*window); image.isValid() && stream.openedOk())
                juce::PNGImageFormat().writeImageToStream (image, stream);

            write ("BILD " + file.getFileName());
        }
    }

    play (true);

    if (window != nullptr)
    {
        write ("SCHLIESSEN");

        if (auto* editor = dynamic_cast<juce::AudioProcessorEditor*> (window->getContentComponent()))
            PluginEditors::tellClosing (*editor);

        window->clearContentComponent();
        window.reset();
    }

    write ("ENTLADEN");
    host.update (Song());
    host.releaseUnused();
    host.forget();
    write ("FERTIG");
}
