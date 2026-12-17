#include "Theme.h"

namespace theme {

juce::Font mono(float size, bool bold) {
    return juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), size, bold ? juce::Font::bold : juce::Font::plain));
}

juce::Font ui(float size, bool bold) {
    if (current != nullptr && (current->font[0] != 0 || !current->mono)) return maxthemes::themeFont(*current, size, bold);
    return juce::Font(juce::FontOptions(size, bold ? juce::Font::bold : juce::Font::plain));
}

juce::Colour readable(juce::Colour c, juce::Colour on, float minContrast) {
    if (maxthemes::contrast(c.getARGB(), on.getARGB()) >= minContrast) return c;
    return maxthemes::contrast(text.getARGB(), on.getARGB()) >= minContrast ? text : on.contrasting(1.f);
}

namespace {
juce::String& currentIdRef() { static juce::String id = kDefaultTheme; return id; }
}
juce::String currentId() { return currentIdRef(); }

void apply(const juce::String& themeId) {
    int i = maxthemes::indexOf(themeId.toRawUTF8());
    if (i < 0) i = maxthemes::indexOf(kDefaultTheme);
    const auto& t = maxthemes::kThemes[i];
    current = &t;
    currentIdRef() = t.id;
    const bool light = maxthemes::luminance(t.bg) > 0.4f;
    const uint32_t toward = light ? 0xff000000u : 0xffffffffu;
    bg = juce::Colour(t.bg);
    // panels step away from the background (the tracker's own panel colour is darker; here they need to stand out)
    const bool ownPanels = juce::Colour(t.panel).getPerceivedBrightness() > bg.getPerceivedBrightness() && !light;
    panel = ownPanels ? juce::Colour(t.panel) : juce::Colour(maxthemes::mix(t.bg, toward, 0.05f));
    panel2 = ownPanels ? juce::Colour(t.btnBg) : juce::Colour(maxthemes::mix(t.bg, toward, 0.1f));
    line = juce::Colour(maxthemes::contrast(t.btnLine, panel.getARGB()) > 1.25f ? t.btnLine : maxthemes::mix(t.bg, toward, 0.2f));
    text = juce::Colour(maxthemes::textOn(t));
    dim = text.interpolatedWith(bg, 0.42f);
    accent = readable(juce::Colour(t.accent), bg, 2.2f);
    good = readable(juce::Colour(t.leds[0]), panel, 2.f);
    warn = readable(juce::Colour(t.leds[1]), panel, 2.f);
    bad = readable(juce::Colour(t.leds[2]), panel, 2.f);
    // the lanes keep the app's colours, darkened as far as needed to read on this background
    struct Lane { juce::Colour* c; uint32_t app; };
    for (auto [c, app] : {Lane{&note, 0xff3fd6d6}, Lane{&inst, 0xffe8d168}, Lane{&vol, 0xff54e06a}, Lane{&fx1, 0xffe8a04a},
                          Lane{&fx2, 0xffe8704a}, Lane{&chord, 0xffe06aa6}, Lane{&drum, 0xffff7a4a}, Lane{&autoLane, 0xffb58ae8}}) {
        juce::Colour col(app);
        for (int k = 0; k < 8 && maxthemes::contrast(col.getARGB(), t.bg) < 2.6f; ++k) col = light ? col.darker(0.25f) : col.brighter(0.25f);
        *c = col;
    }
    const juce::Colour btn(t.btnBg);
    btnText = maxthemes::contrast(t.btnFg, t.btnBg) >= 4.f ? juce::Colour(t.btnFg) : btn.contrasting(1.f);
    onBg = juce::Colour(t.onBg);
    onText = maxthemes::contrast(t.onFg, t.onBg) >= 4.f ? juce::Colour(t.onFg) : onBg.contrasting(1.f);
}

LookAndFeel::LookAndFeel() { refresh(); }

void LookAndFeel::refresh() {
    const juce::Colour btn = current != nullptr ? juce::Colour(current->btnBg) : panel2;
    setColourScheme({bg, panel, panel2, line, text, accent, juce::Colours::black, panel2, text});
    setColour(juce::ResizableWindow::backgroundColourId, bg);
    setColour(juce::TextButton::buttonColourId, btn);
    setColour(juce::TextButton::buttonOnColourId, onBg);
    setColour(juce::TextButton::textColourOffId, btnText);
    setColour(juce::TextButton::textColourOnId, onText);
    setColour(juce::ComboBox::backgroundColourId, btn);
    setColour(juce::ComboBox::outlineColourId, line);
    setColour(juce::ComboBox::textColourId, btnText);
    setColour(juce::ComboBox::arrowColourId, btnText.interpolatedWith(btn, 0.35f));
    setColour(juce::PopupMenu::backgroundColourId, panel);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, onBg);
    setColour(juce::PopupMenu::highlightedTextColourId, onText);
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
    setColour(juce::TooltipWindow::backgroundColourId, panel);
    setColour(juce::TooltipWindow::textColourId, text);
    setColour(juce::TooltipWindow::outlineColourId, line);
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
    const float rad = current != nullptr ? juce::jlimit(0.f, 6.f, current->radius) : 3.f;
    g.setColour(col);
    g.fillRoundedRectangle(r, rad);
    if (current != nullptr && current->bevel && !b.getToggleState()) {  // raised keys (the tracker's inset bevel)
        g.setColour(juce::Colours::white.withAlpha(down ? 0.05f : 0.22f));
        g.fillRect(r.getX(), r.getY(), r.getWidth(), 1.f);
        g.fillRect(r.getX(), r.getY(), 1.f, r.getHeight());
        g.setColour(juce::Colours::black.withAlpha(down ? 0.1f : 0.45f));
        g.fillRect(r.getX(), r.getBottom() - 1.f, r.getWidth(), 1.f);
        g.fillRect(r.getRight() - 1.f, r.getY(), 1.f, r.getHeight());
        return;
    }
    g.setColour(b.getToggleState() ? accent : line);
    g.drawRoundedRectangle(r, rad, 1.f);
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
