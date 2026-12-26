# Windows MSVC build error fixes

1. Removed `setTooltip(...)` from `EqGraph`, because `juce::Component` in the configured JUCE version does not expose that method. This affects only explanatory UI text, not DSP or interaction.
2. Removed `const` from `getCompareSlotState(int)` declaration and definition. JUCE's `AudioProcessorValueTreeState::copyState()` is non-const in the installed JUCE API, so calling it from a const member function is ill-formed. No state format or compare-slot behavior was intentionally changed.

Update 22.12.2026: the remaining C4244 conversion warnings in `EqGraph` (float coordinates passed to the int `drawText` overload) and the C4458 shadowing warning in `PluginEditor` are fixed.
