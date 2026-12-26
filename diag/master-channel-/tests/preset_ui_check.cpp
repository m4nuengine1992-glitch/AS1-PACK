#ifndef JucePlugin_Name
 #define JucePlugin_Name "M4NN4M Master Channel"
#endif
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <functional>
#include <iostream>
#include <windows.h>

void savePng(const juce::Image& image, const char* path)
{
    juce::File out(path);
    out.deleteFile();
    juce::FileOutputStream stream(out);
    juce::PNGImageFormat().writeImageToStream(image, stream);
}

void pump(int ms)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
    while (juce::Time::getMillisecondCounter() < end)
    {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        juce::Timer::callPendingTimersSynchronously();
        Sleep(10);
    }
}

template <typename T>
T* findChild(juce::Component* root, std::function<bool(T&)> match)
{
    if (root == nullptr)
        return nullptr;
    if (auto* typed = dynamic_cast<T*>(root))
        if (match(*typed))
            return typed;
    for (auto* child : root->getChildren())
        if (auto* found = findChild<T>(child, match))
            return found;
    return nullptr;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juce;
    auto processor = std::make_unique<M4NUMasterChannelAudioProcessor>();
    processor->prepareToPlay(48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor->createEditor());
    editor->setSize(1100, 670);
    editor->addToDesktop(juce::ComponentPeer::windowIsTemporary);
    // Put the editor low on screen; this is where the old menu flipped upwards.
    const auto screen = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea;
    editor->setTopLeftPosition(screen.getX() + 20, juce::jmax(screen.getY(), screen.getBottom() - 675));
    std::cout << "screen " << screen.toString() << " editor " << editor->getScreenBounds().toString() << "\n";
    editor->setVisible(true);
    pump(200);
    auto* hwnd = (HWND) editor->getWindowHandle();
    AllowSetForegroundWindow(ASFW_ANY);
    keybd_event(VK_MENU, 0, 0, 0);
    SetForegroundWindow(hwnd);
    keybd_event(VK_MENU, 0, KEYEVENTF_KEYUP, 0);
    editor->toFront(true);
    pump(200);
    std::cout << "foreground " << (int) (GetForegroundWindow() == hwnd) << "\n";

    auto* box = findChild<juce::ComboBox>(editor.get(), [](juce::ComboBox& b) { return b.getNumItems() >= 10; });
    if (box == nullptr)
    {
        std::cout << "preset box missing\n";
        return 1;
    }
    box->showPopup();
    pump(300);
    juce::Component* menu = nullptr;
    for (auto* child : editor->getChildren())
        if (child->getName().isEmpty() && dynamic_cast<juce::ComboBox*>(child) == nullptr
            && child->isVisible() && child->getHeight() > 100 && child != editor->getChildComponent(0))
            menu = child;
    std::cout << "popup active " << (int) box->isPopupActive() << "\n";
    for (auto* child : editor->getChildComponent(0)->getChildren())
        if (juce::String(typeid(*child).name()).contains("MenuWindow"))
            std::cout << "menu on canvas " << child->getBounds().toString()
                      << " box " << box->getBounds().toString()
                      << " opens " << (child->getY() >= box->getBottom() - 1 ? "down" : "UP") << "\n";
    const auto boxInEditor = editor->getLocalArea(box, box->getLocalBounds());
    std::cout << "box " << boxInEditor.toString() << "\n";
    if (menu != nullptr)
    {
        std::cout << "menu inside editor " << menu->getBounds().toString()
                  << " opens " << (menu->getY() >= boxInEditor.getBottom() - 2 ? "down" : "UP") << "\n";
    }
    else
    {
        std::cout << "menu not a child of editor, desktop windows " << juce::Desktop::getInstance().getNumComponents() << "\n";
    }
    savePng(editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f),
        "C:/safe/Master channel/build/ui-preset-menu.png");
    juce::PopupMenu::dismissAllActiveMenus();
    pump(200);

    auto* save = findChild<juce::TextButton>(editor.get(), [](juce::TextButton& b) { return b.getButtonText() == "SAVE"; });
    if (save != nullptr)
    {
        save->triggerClick();
        pump(300);
        juce::AlertWindow* alert = nullptr;
        for (auto* child : editor->getChildren())
            if (auto* a = dynamic_cast<juce::AlertWindow*>(child))
                alert = a;
        std::cout << "save dialog " << (alert != nullptr ? "inside editor " + alert->getBounds().toString() : juce::String("missing")) << "\n";
        savePng(editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f),
            "C:/safe/Master channel/build/ui-preset-save.png");
        if (alert != nullptr)
            alert->exitModalState(0);
        pump(200);
    }
    editor->setSize(880, 536);
    pump(200);
    box->showPopup();
    pump(300);
    savePng(editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f),
        "C:/safe/Master channel/build/ui-preset-menu-small.png");
    juce::PopupMenu::dismissAllActiveMenus();
    pump(200);
    editor->removeFromDesktop();
    editor.reset();
    return 0;
}
