#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_basics/juce_audio_basics.h>

/** Centralized studio-hardware design tokens for AS1 PAC.
    Single source of truth for palette, spacing grid, sizing, radii and typography. */
namespace DesignTokens
{
    // Core industrial graphite / charcoal palette
    inline const juce::Colour background    { 0xff121417 }; // Deep graphite / charcoal
    inline const juce::Colour surface       { 0xff181b20 }; // Secondary dark industrial grey (lanes, strips)
    inline const juce::Colour surfaceActive { 0xff22272f }; // Selected lane / active container
    inline const juce::Colour panel         { 0xff1f2329 }; // Docked panels, browser, headers
    inline const juce::Colour control       { 0xff2a2f37 }; // Brushed-metal neutral grey controls
    inline const juce::Colour controlHover  { 0xff343a44 }; // Hover elevation
    inline const juce::Colour border        { 0xff303640 }; // Crisp structural hairlines
    inline const juce::Colour borderStrong  { 0xff434b58 }; // Focused / emphasized borders

    // Functional signal & state colours (restrained, never decorative)
    inline const juce::Colour amber         { 0xffd98b2b }; // Active states, selection accents
    inline const juce::Colour amberSoft     { 0xffa87028 }; // Muted amber warning / secondary active
    inline const juce::Colour onAmber       { 0xff121417 }; // High-contrast dark ink on amber
    inline const juce::Colour signalGreen   { 0xff4e8c6f }; // Restrained muted studio-LED sage green
    inline const juce::Colour signalWarn    { 0xffc88a2e }; // Muted amber meter warning (-12..-3 dB)
    inline const juce::Colour signalRed     { 0xffc93b42 }; // Controlled red clipping & record armed

    // Typography colours
    inline const juce::Colour textPrimary   { 0xffeaecef }; // Neutral white
    inline const juce::Colour textSecondary { 0xff8e96a3 }; // Balanced neutral grey
    inline const juce::Colour textMuted     { 0xff626a76 }; // Disabled / inactive labels

    // Restrained technical corner radii (studio hardware aesthetic)
    inline constexpr float controlRadius = 4.0f;
    inline constexpr float panelRadius   = 6.0f;
    inline constexpr float capRadius     = 2.0f;

    // Global layout grid & standardized component dimensions
    inline constexpr int gridUnit          = 4;
    inline constexpr int panelPadding      = 8;
    inline constexpr int controlGap        = 4;
    inline constexpr int controlHeight     = 24;
    inline constexpr int compactHeight     = 20;
    inline constexpr int rowHeight         = 22;
    inline constexpr int mixerChannelWidth = 112;
    inline constexpr int mixerMasterWidth  = 118;
    inline constexpr int meterSegmentPx    = 2;
    inline constexpr int meterGapPx        = 1;

    // Typography hierarchy (Inter)
    inline constexpr float fontHeading = 13.0f;
    inline constexpr float fontLabel   = 11.5f;
    inline constexpr float fontValue   = 10.5f;
    inline constexpr float fontMicro   = 9.5f;
}

/** Reusable studio-hardware rendering helpers shared across Mixer, TrackHeader,
    Instrument panels and WindowLook so every control belongs to one cohesive desk. */
namespace StudioControls
{
    /** Draws a matte-black recessed fader track with dB scale markings and a brushed-metal fader cap. */
    void drawVerticalFader (juce::Graphics&, juce::Slider&, juce::Rectangle<int> bounds);

    /** Draws a studio rotary knob with outer bezel, subtle arc track, active indicator arc and needle. */
    void drawRotaryKnob (juce::Graphics&, juce::Rectangle<float> bounds, float value01,
                         bool isHighlighted, bool isDown, bool isEnabled, bool isBipolar = false);

    /** Draws a professional segmented stereo LED meter (green -> muted amber -> controlled red). */
    void drawStereoMeter (juce::Graphics&, juce::Rectangle<int> bounds, float leftGain, float rightGain,
                          bool vertical);

    /** Draws a crisp industrial channel strip body with subtle top accent rule and divider line. */
    void drawChannelFrame (juce::Graphics&, juce::Rectangle<int> bounds, bool selected, juce::Colour accent);

    /** Draws a clean flat metal-grey button with subtle border and optional illuminated amber/red state. */
    void drawStudioButton (juce::Graphics&, juce::Rectangle<float> bounds, juce::Colour baseColour,
                           bool isHighlighted, bool isDown, bool isEnabled,
                           bool flatLeft = false, bool flatRight = false, bool flatTop = false, bool flatBottom = false);
}

