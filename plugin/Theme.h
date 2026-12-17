// MAX Tracker plugin: colours, fonts and the look of the controls. The colours come from the shared MAX themes
// (themes/MaxThemes.h: MAX Tracker, Tracker Mini, MaxSample, the MAX plugins and the Control Hub ReaPacks); the
// default is the plugin's own dark tracker look. The lane colours are the app's and stay the same in every theme.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

#include "MaxThemeJuce.h"

namespace theme {

constexpr const char* kDefaultTheme = "vst-max-tracker";

// The current theme's colours (set by apply()).
inline juce::Colour bg{0xff0b0d10}, panel{0xff13161b}, panel2{0xff1a1e25}, line{0xff262b34}, text{0xffd8dee6},
    dim{0xff7d8794}, accent{0xff4ad9d9}, warn{0xffe8a04a}, bad{0xffe85a5a}, good{0xff54e06a},
    btnText{0xffd8dee6}, onBg{0xff2c8282}, onText{0xffffffff};
inline const maxthemes::Theme* current = nullptr;
/// Switches the colours and the UI font to a shared theme (unknown ids fall back to the default).
void apply(const juce::String& themeId);
/// The id apply() last used.
juce::String currentId();
/// c if it reads on `on`, else the theme's text colour (or black / white).
juce::Colour readable(juce::Colour c, juce::Colour on, float minContrast = 2.6f);
// lane colours (the app's LANE_DEFS); on light themes apply() darkens them until they read on the background
inline juce::Colour note{0xff3fd6d6}, inst{0xffe8d168}, vol{0xff54e06a}, fx1{0xffe8a04a}, fx2{0xffe8704a}, chord{0xffe06aa6},
    drum{0xffff7a4a}, autoLane{0xffb58ae8};

juce::Font mono(float size = 13.f, bool bold = false);
juce::Font ui(float size = 13.f, bool bold = false);

class LookAndFeel : public juce::LookAndFeel_V4 {
public:
    LookAndFeel();
    /// Re-reads the theme colours (after apply()).
    void refresh();
    juce::Font getTextButtonFont(juce::TextButton&, int h) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override { return ui(13.f); }
    juce::Font getPopupMenuFont() override { return ui(14.f); }
    juce::Font getLabelFont(juce::Label&) override { return ui(13.f); }
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool over, bool down) override;
};

}  // namespace theme
