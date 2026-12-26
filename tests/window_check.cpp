// Not a test: films the screen while plugin windows open and close and says how much of them was neither
// the background nor the finished plugin. Windows only, takes a few seconds and covers part of the screen.
// Argument: a folder for the worst picture of each run.

#include "BuiltInPlugins.h"
#include "ui/SteadyWindow.h"

#include <atomic>
#include <cstdlib>
#include <iostream>
#include <thread>

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>

namespace
{
struct Film
{
    explicit Film (RECT r) : area (r), width (r.right - r.left), height (r.bottom - r.top) {}

    using Frame = std::vector<juce::uint32>;

    Frame take() const
    {
        Frame frame ((size_t) (width * height));
        const auto screen = GetDC (nullptr);
        const auto memory = CreateCompatibleDC (screen);
        const auto bitmap = CreateCompatibleBitmap (screen, width, height);
        const auto old = SelectObject (memory, bitmap);
        BitBlt (memory, 0, 0, width, height, screen, area.left, area.top, SRCCOPY | CAPTUREBLT);
        SelectObject (memory, old);
        BITMAPINFO info {};
        info.bmiHeader.biSize = sizeof (info.bmiHeader);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        GetDIBits (memory, bitmap, 0, (UINT) height, frame.data(), &info, DIB_RGB_COLORS);
        DeleteObject (bitmap);
        DeleteDC (memory);
        ReleaseDC (nullptr, screen);
        return frame;
    }

    void save (const Frame& frame, const juce::File& file) const
    {
        juce::Image picture (juce::Image::RGB, width, height, false);

        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
                picture.setPixelAt (x, y, juce::Colour (0xff000000 | frame[(size_t) (y * width + x)]));

        file.deleteFile();

        if (juce::FileOutputStream out (file); out.openedOk())
            juce::PNGImageFormat().writeImageToStream (picture, out);
    }

    RECT area;
    int width, height;
};

struct PluginWindow final : public juce::DocumentWindow
{
    explicit PluginWindow (juce::AudioProcessor& processor) : DocumentWindow (processor.getName(), juce::Colour (0xff30343a), closeButton)
    {
        setTitleBarHeight (26);
        auto* editor = processor.createEditorAndMakeActive();
        setResizable (editor->isResizable(), false);
        setContentOwned (editor, true);
        setTopLeftPosition (120, 80);
        setAlwaysOnTop (true);
    }

    ~PluginWindow() override { clearContentComponent(); }
    void closeButtonPressed() override {}
};

void wait (int milliseconds) { juce::MessageManager::getInstance()->runDispatchLoopUntil (milliseconds); }

bool same (juce::uint32 a, juce::uint32 b)
{
    const auto apart = [&] (int shift) { return std::abs ((int) ((a >> shift) & 255) - (int) ((b >> shift) & 255)); };
    return apart (0) < 12 && apart (8) < 12 && apart (16) < 12;
}

void run (juce::AudioProcessor& plugin, bool steady, const juce::File& pictures)
{
    auto window = std::make_unique<PluginWindow> (plugin);
    RECT r {};
    GetWindowRect (static_cast<HWND> (window->getPeer()->getNativeHandle()), &r);
    const Film film (r);
    const auto before = film.take();

    std::vector<std::pair<double, Film::Frame>> frames;
    std::atomic<bool> filming { true };
    const auto start = juce::Time::getMillisecondCounterHiRes();
    std::thread camera ([&] { while (filming) { const auto now = juce::Time::getMillisecondCounterHiRes() - start; frames.emplace_back (now, film.take()); Sleep (2); } });

    if (steady)
        SteadyWindow::show (*window);
    else
    {
        window->setVisible (true);
        window->toFront (true);
    }

    wait (900);
    const auto done = film.take();
    const auto closing = juce::Time::getMillisecondCounterHiRes() - start;

    if (steady)
        SteadyWindow::hide (*window);

    window.reset();
    wait (600);
    filming = false;
    camera.join();

    for (const bool isClosing : { false, true })
    {
        double worst = 0.0, first = 0.0, last = 0.0;
        const Film::Frame* picture = nullptr;
        int count = 0;

        for (const auto& [time, frame] : frames)
        {
            if ((time >= closing) != isClosing || (! isClosing && time > 700.0)) // moving meters are no fault
                continue;

            size_t odd = 0;

            for (size_t i = 0; i < frame.size(); ++i)
                odd += same (frame[i], before[i]) || same (frame[i], done[i]) ? 0 : 1;

            const auto share = 100.0 * (double) odd / (double) frame.size();

            if (share > 25.0)
            {
                first = count++ == 0 ? time : first;
                last = time;
            }

            if (share > worst)
            {
                worst = share;
                picture = &frame;
            }
        }

        const auto what = plugin.getName() + (steady ? " neu " : " alt ") + (isClosing ? "zu" : "auf");
        std::cout << what << ": schlimmstes Bild " << juce::String (worst, 1) << " % fremd, " << count << " Bilder ueber 25 %"
                  << (count > 0 ? ", " + juce::String (first, 0) + " bis " + juce::String (last, 0) + " ms" : juce::String()) << std::endl;

        if (picture != nullptr)
            film.save (*picture, pictures.getChildFile (what.replaceCharacter (' ', '-') + ".png"));
    }

    film.save (done, pictures.getChildFile (plugin.getName().replaceCharacter (' ', '-') + "-fertig.png"));
    std::cout << "  Bilder: " << frames.size() << std::endl;
}
}

int main (int numArguments, char** arguments)
{
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto pictures = numArguments > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (arguments[1])) : juce::File::getCurrentWorkingDirectory();
    pictures.createDirectory();

    for (auto* create : { &createMasterChannel, &createVok4lz, &createEqualiser })
        for (const bool steady : { false, true, false, true })
        {
            const auto plugin = create();
            plugin->setRateAndBufferSizeDetails (44100.0, 256);
            plugin->prepareToPlay (44100.0, 256);
            run (*plugin, steady, pictures);
        }

    return 0;
}
