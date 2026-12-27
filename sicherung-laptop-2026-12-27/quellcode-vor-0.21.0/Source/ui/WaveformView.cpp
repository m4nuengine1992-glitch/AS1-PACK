#include "WaveformView.h"

WaveformView::WaveformView (PlaybackEngine& e)
    : engine (e),
      thumbnail (256, e.getFormats(), cache)
{
    thumbnail.addChangeListener (this);
    setMouseCursor (juce::MouseCursor::IBeamCursor);
}

WaveformView::~WaveformView()
{
    thumbnail.removeChangeListener (this);
}

void WaveformView::setFile (const juce::File& file)
{
    thumbnail.setSource (new juce::FileInputSource (file));
    repaint();
}

int WaveformView::getPlayheadX() const
{
    const auto length = engine.getLengthSeconds();
    return length > 0.0 ? juce::roundToInt (engine.getPositionSeconds() / length * (getWidth() - 2)) : 0;
}

void WaveformView::updatePlayhead()
{
    const int x = getPlayheadX();

    if (x == playheadX)
        return;

    repaint (playheadX - 1, 0, 4, getHeight());
    playheadX = x;
    repaint (playheadX - 1, 0, 4, getHeight());
}

void WaveformView::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff101214));

    if (! engine.isLoaded())
    {
        g.setColour (juce::Colour (0xff9aa1a8));
        g.setFont (juce::FontOptions (17.0f));
        g.drawText (juce::String::fromUTF8 ("Zieh eine WAV hier rein oder klick auf Öffnen"), getLocalBounds(), juce::Justification::centred);
        return;
    }

    g.setColour (juce::Colour (0xff8d99a5));
    thumbnail.drawChannels (g, getLocalBounds().reduced (0, 8), 0.0, engine.getLengthSeconds(), 1.0f);
    g.setColour (juce::Colour (0xffe03a3a));
    g.fillRect (playheadX, 0, 2, getHeight());
}

void WaveformView::resized()
{
    playheadX = getPlayheadX();
}

void WaveformView::mouseDown (const juce::MouseEvent& e)
{
    mouseDrag (e);
}

void WaveformView::mouseDrag (const juce::MouseEvent& e)
{
    if (engine.isLoaded() && getWidth() > 0)
        engine.seek (engine.getLengthSeconds() * juce::jlimit (0.0, 1.0, (double) e.x / getWidth()));
}

void WaveformView::changeListenerCallback (juce::ChangeBroadcaster*)
{
    repaint();
}
