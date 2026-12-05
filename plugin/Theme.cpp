#include "Theme.h"

namespace theme {

juce::Font mono(float size, bool bold) {
    return juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), size, bold ? juce::Font::bold : juce::Font::plain));
}

juce::Font ui(float size, bool bold) { return juce::Font(juce::FontOptions(size, bold ? juce::Font::bold : juce::Font::plain)); }

LookAndFeel::LookAndFeel() {
    setColourScheme({bg, panel, panel2, line, text, accent, juce::Colours::black, panel2, text});
    setColour(juce::ResizableWindow::backgroundColourId, bg);
    setColour(juce::TextButton::buttonColourId, panel2);
    setColour(juce::TextButton::buttonOnColourId, accent.darker(0.4f));
    setColour(juce::TextButton::textColourOffId, text);
    setColour(juce::TextButton::textColourOnId, juce::Colours::white);
    setColour(juce::ComboBox::backgroundColourId, panel2);
    setColour(juce::ComboBox::outlineColourId, line);
    setColour(juce::ComboBox::textColourId, text);
    setColour(juce::ComboBox::arrowColourId, dim);
    setColour(juce::PopupMenu::backgroundColourId, panel);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, accent.darker(0.5f));
    setColour(juce::PopupMenu::textColourId, text);
    setColour(juce::PopupMenu::headerTextColourId, accent);
    setColour(juce::Label::textColourId, text);
    setColour(juce::Slider::backgroundColourId, line);
    setColour(juce::Slider::trackColourId, accent.darker(0.3f));
    setColour(juce::Slider::thumbColourId, accent);
    setColour(juce::Slider::textBoxTextColourId, text);
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour(juce::TextEditor::backgroundColourId, panel2);
    setColour(juce::TextEditor::outlineColourId, line);
    setColour(juce::TextEditor::focusedOutlineColourId, accent);
    setColour(juce::TextEditor::textColourId, text);
    setColour(juce::ToggleButton::textColourId, text);
    setColour(juce::ToggleButton::tickColourId, accent);
    setColour(juce::ScrollBar::thumbColourId, line.brighter(0.3f));
    setColour(juce::AlertWindow::backgroundColourId, panel);
    setColour(juce::AlertWindow::textColourId, text);
}

juce::Font LookAndFeel::getTextButtonFont(juce::TextButton&, int h) { return ui(juce::jmin(13.f, h * 0.55f), true); }

void LookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour& c, bool over, bool down) {
    auto r = b.getLocalBounds().toFloat().reduced(0.5f);
    auto col = b.getToggleState() ? b.findColour(juce::TextButton::buttonOnColourId) : c;
    if (down) col = col.brighter(0.2f);
    else if (over) col = col.brighter(0.08f);
    g.setColour(col);
    g.fillRoundedRectangle(r, 3.f);
    g.setColour(b.getToggleState() ? accent : line);
    g.drawRoundedRectangle(r, 3.f, 1.f);
}

void LookAndFeel::drawToggleButton(juce::Graphics& g, juce::ToggleButton& b, bool over, bool) {
    auto r = b.getLocalBounds().toFloat();
    auto box = r.removeFromLeft(r.getHeight()).reduced(4.f);
    g.setColour(b.getToggleState() ? accent : (over ? line.brighter(0.3f) : line));
    g.fillRoundedRectangle(box, 2.f);
    if (b.getToggleState()) {
        g.setColour(bg);
        g.fillRoundedRectangle(box.reduced(box.getWidth() * 0.3f), 1.f);
    }
    g.setColour(b.findColour(juce::ToggleButton::textColourId));
    g.setFont(ui(12.5f, true));
    g.drawText(b.getButtonText(), r.withTrimmedLeft(3.f), juce::Justification::centredLeft, true);
}

}  // namespace theme
