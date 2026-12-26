#ifndef JucePlugin_Name
 #define JucePlugin_Name "M4NN4M VOK4LZ"
#endif
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <iostream>
#include <windows.h>

static void pump(int ms)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
    while (juce::Time::getMillisecondCounter() < end)
    {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        juce::Timer::callPendingTimersSynchronously();
        juce::Thread::sleep(5);
    }
}

static juce::Component* findByTooltip(juce::Component& root, const juce::String& tip)
{
    if (auto* tipClient = dynamic_cast<juce::SettableTooltipClient*>(&root))
        if (tipClient->getTooltip() == tip)
            return &root;
    for (auto* child : root.getChildren())
        if (auto* found = findByTooltip(*child, tip))
            return found;
    return nullptr;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto processor = std::make_unique<M4NUVOK4LZAudioProcessor>();
    processor->prepareToPlay(48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor->createEditor());
    for (int width : { 1536, 1100 })
    {
        editor->setSize(width, width * 983 / 1536);
        editor->addToDesktop(juce::ComponentPeer::windowHasTitleBar);
        editor->setTopLeftPosition(60, 60);
        editor->setVisible(true);
        pump(300);
        auto* box = dynamic_cast<juce::ComboBox*>(findByTooltip(*editor, "Choose a factory or user preset."));
        if (box == nullptr)
        {
            std::cout << "no box\n";
            return 1;
        }
        const int childrenBefore = editor->getNumChildComponents();
        const int desktopBefore = juce::Desktop::getInstance().getNumComponents();
        box->showPopup();
        pump(400);
        std::cout << "width " << width << " box screen " << box->getScreenBounds().toString()
                  << " editor screen " << editor->getScreenBounds().toString()
                  << " popupShown " << (int) box->isPopupActive()
                  << " children " << childrenBefore << "->" << editor->getNumChildComponents()
                  << " desktop " << desktopBefore << "->" << juce::Desktop::getInstance().getNumComponents() << "\n";
        for (auto* child : editor->getChildren())
            if (child->getName().isEmpty() && dynamic_cast<juce::ComboBox*>(child) == nullptr && child->isVisible())
                std::cout << "  child " << child->getBounds().toString() << " screen " << child->getScreenBounds().toString()
                          << " opaque " << (int) child->isOpaque() << "\n";
        for (int i = 0; i < juce::Desktop::getInstance().getNumComponents(); ++i)
        {
            auto* c = juce::Desktop::getInstance().getComponent(i);
            std::cout << "  desktop " << c->getScreenBounds().toString() << " visible " << (int) c->isVisible() << "\n";
        }
        juce::PopupMenu::dismissAllActiveMenus();
        pump(200);
        for (int withParent = 0; withParent < 2; ++withParent)
        {
            juce::PopupMenu menu;
            for (int i = 1; i <= 60; ++i)
                menu.addItem(i, "Item " + juce::String(i));
            auto options = juce::PopupMenu::Options().withTargetComponent(box);
            if (withParent == 1)
                options = options.withParentComponent(editor.get());
            menu.showMenuAsync(options);
            pump(300);
            std::cout << "  manual parent " << withParent << " active " << juce::PopupMenu::dismissAllActiveMenus()
                      << " children " << editor->getNumChildComponents()
                      << " desktop " << juce::Desktop::getInstance().getNumComponents() << "\n";
            pump(200);
        }
        editor->removeFromDesktop();
    }
    editor.reset();
    return 0;
}
