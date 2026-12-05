// MAX Tracker plugin: colours, fonts and the look of the controls (the web app's dark tracker look and lane colours).
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace theme {

const juce::Colour bg{0xff0b0d10}, panel{0xff13161b}, panel2{0xff1a1e25}, line{0xff262b34}, text{0xffd8dee6},
    dim{0xff7d8794}, accent{0xff4ad9d9}, warn{0xffe8a04a}, bad{0xffe85a5a}, good{0xff54e06a};
// lane colours (the app's LANE_DEFS)
const juce::Colour note{0xff3fd6d6}, inst{0xffe8d168}, vol{0xff54e06a}, fx1{0xffe8a04a}, fx2{0xffe8704a}, chord{0xffe06aa6},
    drum{0xffff7a4a}, autoLane{0xffb58ae8};

juce::Font mono(float size = 13.f, bool bold = false);
juce::Font ui(float size = 13.f, bool bold = false);

class LookAndFeel : public juce::LookAndFeel_V4 {
public:
    LookAndFeel();
    juce::Font getTextButtonFont(juce::TextButton&, int h) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override { return ui(13.f); }
    juce::Font getPopupMenuFont() override { return ui(14.f); }
    juce::Font getLabelFont(juce::Label&) override { return ui(13.f); }
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool over, bool down) override;
};

}  // namespace theme
