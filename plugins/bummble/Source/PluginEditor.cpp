#include "PluginEditor.h"
#include "UiColours.h"
#include "BinaryData.h"

namespace {
namespace ui = bummble::ui;
const juce::Colour accent { ui::accent }, accentDark { ui::accentDark }, ink { ui::ink }, steel { ui::steel };
constexpr float pi = juce::MathConstants<float>::pi;
constexpr float knobStart = 1.25f * pi, knobEnd = 2.75f * pi;
constexpr int plateW = 1000, plateH = 600;

juce::Font font(float size, bool bold = true)
{
    return juce::Font(juce::FontOptions(size, bold ? juce::Font::bold : juce::Font::plain));
}

juce::Point<float> onCircle(juce::Point<float> c, float r, float angle)
{
    return { c.x + r * std::sin(angle), c.y - r * std::cos(angle) };
}

juce::Font slant(float size)
{
    return font(size).italicised().withHorizontalScale(1.08f);
}

juce::Path polygon(std::initializer_list<juce::Point<float>> points)
{
    juce::Path path;
    bool first = true;
    for (auto p : points) {
        if (first) path.startNewSubPath(p);
        else path.lineTo(p);
        first = false;
    }
    path.closeSubPath();
    return path;
}

// Slanted black/yellow warning tape.
void hazard(juce::Graphics& g, juce::Rectangle<float> area)
{
    juce::Graphics::ScopedSaveState clip(g);
    g.reduceClipRegion(area.toNearestInt());
    g.setColour(ink);
    g.fillRect(area);
    g.setColour(accent);
    const float h = area.getHeight();
    for (float x = area.getX() - h; x < area.getRight() + h; x += 34.0f)
        g.fillPath(polygon({ { x, area.getBottom() }, { x + h, area.getY() }, { x + h + 17.0f, area.getY() }, { x + 17.0f, area.getBottom() } }));
}

// Hex-head bolt.
void drawBolt(juce::Graphics& g, float x, float y, float turn)
{
    const juce::Point<float> c { x, y };
    g.setColour(juce::Colours::black.withAlpha(0.35f));
    g.fillEllipse(x - 11.0f, y - 9.0f, 25.0f, 25.0f);
    g.setGradientFill({ juce::Colour(0xff77797d), x - 9.0f, y - 10.0f, juce::Colour(0xff101113), x + 10.0f, y + 11.0f, false });
    g.fillEllipse(x - 12.0f, y - 12.0f, 24.0f, 24.0f);
    juce::Path hex;
    hex.addPolygon(c, 6, 8.0f, turn);
    g.setColour(juce::Colour(0xff3c3e42));
    g.fillPath(hex);
    g.setColour(ink);
    g.strokePath(hex, juce::PathStrokeType(1.2f));
}
}

HardwareLookAndFeel::HardwareLookAndFeel()
{
    setColour(juce::Slider::textBoxTextColourId, accent);
    setColour(juce::Slider::textBoxBackgroundColourId, ink);
    setColour(juce::Slider::textBoxOutlineColourId, ink);
}

juce::Font HardwareLookAndFeel::getLabelFont(juce::Label&) { return slant(15.0f); }

void HardwareLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&,
                                               bool highlighted, bool down)
{
    const auto r = b.getLocalBounds().toFloat().reduced(1.0f);
    const auto shape = polygon({ { r.getX() + 12.0f, r.getY() }, { r.getRight(), r.getY() },
                                 { r.getRight() - 12.0f, r.getBottom() }, { r.getX(), r.getBottom() } });
    const bool on = b.getToggleState();
    g.setColour(on ? ink : accent.brighter(highlighted || down ? 0.3f : 0.0f));
    g.fillPath(shape);
    g.setColour(ink);
    g.strokePath(shape, juce::PathStrokeType(on ? 2.0f : 3.0f));
}

void HardwareLookAndFeel::drawButtonText(juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setFont(slant(b.getHeight() < 30 ? 14.0f : 19.0f));
    g.setColour(b.getToggleState() ? accent : ink);
    g.drawText(b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
}

void HardwareLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                                           float position, float startAngle, float endAngle, juce::Slider&)
{
    const auto area = juce::Rectangle<int>(x, y, width, height).toFloat();
    const auto c = area.getCentre();
    const float outer = juce::jmin(area.getWidth(), area.getHeight()) * 0.5f;
    const float r = outer - 15.0f;
    const float angle = startAngle + position * (endAngle - startAngle);

    // Black dial with power-bar segments that grow towards maximum.
    g.setColour(ink);
    g.fillEllipse(juce::Rectangle<float>(2.0f * outer, 2.0f * outer).withCentre(c));
    constexpr int segments = 21;
    const float step = (endAngle - startAngle) / segments;
    for (int i = 0; i < segments; ++i) {
        const float a = startAngle + static_cast<float>(i) * step;
        const float inner = outer - 6.0f - 7.0f * static_cast<float>(i) / (segments - 1);
        juce::Path segment;
        segment.addPieSegment(c.x - outer + 3.0f, c.y - outer + 3.0f, 2.0f * outer - 6.0f, 2.0f * outer - 6.0f,
                              a + 0.02f, a + step - 0.02f, inner / (outer - 3.0f));
        const bool lit = position > 0.0f && static_cast<float>(i) / segments < position;
        g.setColour(lit ? accent : juce::Colour(0xff3a3b3e));
        g.fillPath(segment);
    }

    // Saw-tooth grip ring, turns with the knob.
    juce::Path teeth;
    teeth.addStar(c, 18, r * 0.86f, r, angle);
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillPath(teeth, juce::AffineTransform::translation(3.0f, 5.0f));
    g.setGradientFill({ juce::Colour(0xff6a6c70), c.x - r, c.y - r, juce::Colour(0xff121315), c.x + r, c.y + r, false });
    g.fillPath(teeth);
    g.setColour(ink);
    g.strokePath(teeth, juce::PathStrokeType(1.5f));

    // Black anodised cap.
    const float cap = r * 0.74f;
    const auto top = juce::Rectangle<float>(2.0f * cap, 2.0f * cap).withCentre(c);
    g.setGradientFill({ juce::Colour(0xff404246), top.getX(), top.getY(), juce::Colour(0xff060607), top.getRight(), top.getBottom(), false });
    g.fillEllipse(top);
    for (float ring = cap * 0.9f; ring > 4.0f; ring -= 3.0f) {
        g.setColour(juce::Colours::white.withAlpha(0.04f));
        g.drawEllipse(juce::Rectangle<float>(2.0f * ring, 2.0f * ring).withCentre(c), 0.8f);
    }
    g.setColour(juce::Colours::white.withAlpha(0.18f));
    juce::Path shine;
    shine.addCentredArc(c.x, c.y, cap - 2.0f, cap - 2.0f, 0.0f, -1.9f, -0.2f, true);
    g.strokePath(shine, juce::PathStrokeType(2.0f));

    // Stinger pointer.
    g.setColour(accent);
    g.fillPath(polygon({ onCircle(c, r - 1.0f, angle), onCircle(c, cap * 0.2f, angle - 0.6f),
                         onCircle(c, cap * 0.2f, angle + 0.6f) }));
}

void VuMeter::setReduction(float db) noexcept { target_ = juce::jlimit(0.0f, 20.0f, db); }
void VuMeter::snapTo(float db) noexcept { setReduction(db); shown_ = target_; }

void VuMeter::advance()
{
    const float next = shown_ + 0.35f * (target_ - shown_);
    if (std::abs(next - shown_) > 0.005f) { shown_ = next; repaint(); }
}

void VuMeter::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const auto cut = [](juce::Rectangle<float> a, float k) {
        return polygon({ { a.getX() + k, a.getY() }, { a.getRight() - k, a.getY() }, { a.getRight(), a.getY() + k },
                         { a.getRight(), a.getBottom() - k }, { a.getRight() - k, a.getBottom() },
                         { a.getX() + k, a.getBottom() }, { a.getX(), a.getBottom() - k }, { a.getX(), a.getY() + k } });
    };
    g.setColour(ink);
    g.fillPath(cut(bounds, 26.0f));
    const auto face = bounds.reduced(12.0f);
    juce::Graphics::ScopedSaveState clip(g);
    g.reduceClipRegion(cut(face, 18.0f));
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff34322a), face.getCentreX(), face.getBottom(),
                                           juce::Colour(0xff09090a), face.getX(), face.getY(), true));
    g.fillRect(face);

    const juce::Point<float> pivot { face.getCentreX(), face.getBottom() + 34.0f };
    const float radius = face.getHeight() - 10.0f;
    const float span = 0.82f;
    auto angleFor = [span](float db) { return span * (1.0f - 2.0f * db / 20.0f); };

    // Danger zone: heavy reduction, left half of the scale.
    juce::Path danger;
    danger.addCentredArc(pivot.x, pivot.y, radius + 4.0f, radius + 4.0f, 0.0f, angleFor(20.0f), angleFor(10.0f), true);
    g.setColour(accent);
    g.strokePath(danger, juce::PathStrokeType(9.0f));
    juce::Path arc;
    arc.addCentredArc(pivot.x, pivot.y, radius, radius, 0.0f, -span, span, true);
    g.strokePath(arc, juce::PathStrokeType(2.0f));
    for (int db = 0; db <= 20; ++db) {
        const float a = angleFor(static_cast<float>(db));
        const bool major = db % 5 == 0;
        g.setColour(accent);
        g.drawLine({ onCircle(pivot, radius, a), onCircle(pivot, radius + (major ? 15.0f : 8.0f), a) }, major ? 3.0f : 1.4f);
        if (major) {
            g.setFont(slant(15.0f));
            g.drawText(juce::String(db), juce::Rectangle<float>(34.0f, 18.0f).withCentre(onCircle(pivot, radius + 27.0f, a)),
                       juce::Justification::centred);
        }
    }
    g.setFont(slant(15.0f));
    g.drawText("GAIN REDUCTION", face.withTrimmedTop(face.getHeight() * 0.55f).withHeight(20.0f), juce::Justification::centred);

    const float a = angleFor(shown_);
    const auto needle = polygon({ onCircle(pivot, radius + 14.0f, a), onCircle(pivot, 50.0f, a - 0.09f),
                                  onCircle(pivot, 50.0f, a + 0.09f) });
    g.setColour(accent.withAlpha(0.25f));
    g.strokePath(needle, juce::PathStrokeType(6.0f));
    g.setColour(juce::Colours::white);
    g.fillPath(needle);
    g.setColour(accent);
    g.fillEllipse(juce::Rectangle<float>(96.0f, 96.0f).withCentre(pivot));
    g.setColour(ink);
    g.fillEllipse(juce::Rectangle<float>(84.0f, 84.0f).withCentre(pivot));
}

Faceplate::Faceplate(BummbleGAudioProcessor& p) : processor_(p)
{
    setLookAndFeel(&look_);
    setSize(plateW, plateH);
    setOpaque(true);

    meter.setBounds(260, 120, 480, 210);
    addAndMakeVisible(meter);

    addKnob(threshold_, "threshold", " dB", { 55, 138, 180, 196 });
    addKnob(attack_, "attack", " ms", { 80, 386, 140, 156 });
    addKnob(release_, "release", " ms", { 310, 386, 140, 156 });
    addKnob(sidechain_, "schpf", "", { 550, 386, 140, 156 });
    addKnob(mix_, "mix", " %", { 780, 386, 140, 156 });

    autoRelease_.setClickingTogglesState(true);
    autoRelease_.setBounds(334, 546, 92, 24);
    addAndMakeVisible(autoRelease_);
    autoReleaseAttachment_ = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor_.parameters, "autorelease", autoRelease_);

    auto* ratio = processor_.parameters.getParameter("ratio");
    const char* names[] = { "4:1", "8:1", "12:1", "20:1", "ALL" };
    for (int i = 0; i <= bummble::allButtonsIndex; ++i) {
        auto& b = ratioButtons_[i];
        b.setButtonText(names[i]);
        b.setRadioGroupId(1);
        b.setClickingTogglesState(true);
        b.setBounds(763 + (i % 2) * 86, 144 + (i / 2) * 50, i == bummble::allButtonsIndex ? 164 : 78, 42);
        b.onClick = [this, i] {
            if (ratioButtons_[i].getToggleState())
                ratioAttachment_->setValueAsCompleteGesture(static_cast<float>(i));
        };
        addAndMakeVisible(b);
    }
    ratioAttachment_ = std::make_unique<juce::ParameterAttachment>(*ratio, [this](float value) {
        ratioButtons_[juce::jlimit(0, bummble::allButtonsIndex, juce::roundToInt(value))].setToggleState(true, juce::dontSendNotification);
    });
    ratioAttachment_->sendInitialUpdate();

    bool turned = false;
    for (const char* id : { "input", "output" }) {
        auto* gain = processor_.parameters.getParameter(id);
        turned = turned || std::abs(gain->convertFrom0to1(gain->getValue())) > 0.05f;
    }
    resetGains_.onClick = [this] {
        for (const char* id : { "input", "output" }) {
            auto* gain = processor_.parameters.getParameter(id);
            gain->beginChangeGesture();
            gain->setValueNotifyingHost(gain->convertTo0to1(0.0f));
            gain->endChangeGesture();
        }
        resetGains_.setVisible(false);
    };
    resetGains_.setBounds(775, 306, 140, 26);
    addChildComponent(resetGains_);
    resetGains_.setVisible(turned);
    drawBackground();
}

Faceplate::~Faceplate() { setLookAndFeel(nullptr); }

void Faceplate::addKnob(juce::Slider& s, const char* paramId, const juce::String& suffix, juce::Rectangle<int> bounds)
{
    addAndMakeVisible(s); // first, so the text box picks up our colours
    s.setBounds(bounds);
    s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 92, 24);
    s.setRotaryParameters(knobStart, knobEnd, true);
    attachments_.add(new juce::AudioProcessorValueTreeState::SliderAttachment(processor_.parameters, paramId, s));
    s.setTextValueSuffix(suffix);
    s.updateText();
}

// Static art is rendered once at 2x so it stays sharp when the window grows.
void Faceplate::drawBackground()
{
    background_ = juce::Image(juce::Image::RGB, plateW * 2, plateH * 2, true);
    juce::Graphics g(background_);
    g.addTransform(juce::AffineTransform::scale(2.0f));

    g.setGradientFill({ accent, 0.0f, 0.0f, accentDark, 0.0f, static_cast<float>(plateH), false });
    g.fillAll();

    // Honeycomb, fading in from the sides.
    constexpr float cell = 17.0f;
    const float dx = cell * 1.732f, dy = cell * 1.5f;
    for (int row = 0; row * dy < plateH + cell; ++row)
        for (int col = 0; col * dx < plateW + cell; ++col) {
            const juce::Point<float> c { col * dx + (row % 2) * dx * 0.5f, row * dy };
            const float edge = std::abs(c.x - plateW * 0.5f) / (plateW * 0.5f);
            juce::Path hex;
            hex.addPolygon(c, 6, cell - 2.0f);
            g.setColour(ink.withAlpha(0.03f + 0.13f * edge * edge));
            g.strokePath(hex, juce::PathStrokeType(2.0f));
        }

    // Scratches in the paint. Fixed seed so they never move.
    juce::Random random(23);
    for (int i = 0; i < 700; ++i) {
        const float x = random.nextFloat() * plateW, y = random.nextFloat() * plateH;
        const float length = 3.0f + random.nextFloat() * 22.0f;
        g.setColour((random.nextInt(3) == 0 ? juce::Colours::white : ink).withAlpha(0.08f + random.nextFloat() * 0.2f));
        g.drawLine(x, y, x + length, y - length * (0.2f + random.nextFloat() * 0.5f), 0.7f);
    }

    // Header slab with torn claw cuts.
    g.setColour(ink);
    g.fillPath(polygon({ { 0.0f, 0.0f }, { 1000.0f, 0.0f }, { 1000.0f, 70.0f }, { 722.0f, 70.0f },
                         { 690.0f, 102.0f }, { 310.0f, 102.0f }, { 278.0f, 70.0f }, { 0.0f, 70.0f } }));
    for (float x : { 736.0f, 764.0f, 792.0f }) {
        g.setColour(accent);
        g.fillPath(polygon({ { x + 34.0f, 8.0f }, { x + 46.0f, 8.0f }, { x, 66.0f } }));
    }
    g.setColour(accent);
    g.setFont(slant(54.0f));
    g.drawText("BUMMBLE-G", 286, 14, 428, 60, juce::Justification::centred);
    g.setColour(juce::Colours::white);
    g.setFont(slant(13.0f));
    g.drawText("FET FEEDBACK COMPRESSOR", 310, 78, 380, 16, juce::Justification::centred);
    g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
    g.drawImage(juce::ImageCache::getFromMemory(BinaryData::m4nn4mlogo_png, BinaryData::m4nn4mlogo_pngSize),
                juce::Rectangle<float>(56.0f, 18.0f, 222.0f, 34.0f), juce::RectanglePlacement::xLeft);
    const juce::Point<float> lamp { 920.0f, 35.0f };
    g.setColour(accent.withAlpha(0.35f));
    g.fillEllipse(juce::Rectangle<float>(30.0f, 30.0f).withCentre(lamp));
    g.setColour(accent);
    g.fillEllipse(juce::Rectangle<float>(15.0f, 15.0f).withCentre(lamp));
    g.setColour(juce::Colours::white);
    g.fillEllipse(lamp.x - 4.0f, lamp.y - 5.0f, 4.5f, 3.5f);

    hazard(g, { 0.0f, 576.0f, static_cast<float>(plateW), 24.0f });
    g.setColour(ink);
    g.fillRect(360, 576, 280, 24);
    g.setColour(accent);
    g.setFont(slant(11.0f));
    g.drawText("PROTOTYPE  /  NOT YET HARDWARE-MEASURED", 360, 576, 280, 24, juce::Justification::centred);
    g.setColour(ink);
    g.fillPath(polygon({ { 40.0f, 354.0f }, { 960.0f, 354.0f }, { 950.0f, 360.0f }, { 50.0f, 360.0f } }));

    for (auto p : { juce::Point<float> { 30.0f, 35.0f }, { 970.0f, 35.0f }, { 26.0f, 552.0f }, { 974.0f, 552.0f } })
        drawBolt(g, p.x, p.y, p.x * 0.013f);

    auto label = [&g](const char* text, juce::Rectangle<int> area, float size) {
        g.setColour(ink);
        g.setFont(slant(size));
        g.drawText(text, area, juce::Justification::centred);
    };
    label("THRESHOLD", { 55, 114, 180, 22 }, 22.0f);
    label("RATIO", { 755, 114, 180, 22 }, 22.0f);
    label("ATTACK", { 80, 363, 140, 22 }, 18.0f);
    label("RELEASE", { 310, 363, 140, 22 }, 18.0f);
    label("SC LOW CUT", { 550, 363, 140, 22 }, 18.0f);
    label("MIX", { 780, 363, 140, 22 }, 18.0f);
}

void Faceplate::paint(juce::Graphics& g)
{
    g.drawImage(background_, getLocalBounds().toFloat());
}

BummbleGAudioProcessorEditor::BummbleGAudioProcessorEditor(BummbleGAudioProcessor& p)
    : AudioProcessorEditor(&p), processor_(p), plate_(p)
{
    addAndMakeVisible(plate_);
    plate_.meter.snapTo(-processor_.getGainReductionDb());
    setResizable(true, true);
    getConstrainer()->setFixedAspectRatio(static_cast<double>(plateW) / plateH);
    setResizeLimits(750, 450, 1500, 900);
    setSize(plateW, plateH);
    startTimerHz(30);
}

void BummbleGAudioProcessorEditor::resized()
{
    plate_.setTransform(juce::AffineTransform::scale(static_cast<float>(getWidth()) / plateW));
}

void BummbleGAudioProcessorEditor::timerCallback()
{
    plate_.meter.setReduction(-processor_.getGainReductionDb());
    plate_.meter.advance();
}
