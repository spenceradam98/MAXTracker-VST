#include "PatternGrid.h"

#include "Theme.h"
#include "Util.h"

std::vector<std::vector<mt::Step>> PatternGrid::clip_;

namespace {
// The app's QWERTY piano (lib/trackerUtils.js QWERTY_LOWER / QWERTY_UPPER), plus the usual tracker extensions.
int semitoneForKey(juce::juce_wchar c) {
    switch (juce::CharacterFunctions::toLowerCase(c)) {
        case 'z': return 0;  case 's': return 1;  case 'x': return 2;  case 'd': return 3;  case 'c': return 4;
        case 'v': return 5;  case 'g': return 6;  case 'b': return 7;  case 'h': return 8;  case 'n': return 9;
        case 'j': return 10; case 'm': return 11; case ',': return 12; case 'l': return 13; case '.': return 14;
        case ';': return 15; case '/': return 16;
        case 'q': return 12; case '2': return 13; case 'w': return 14; case '3': return 15; case 'e': return 16;
        case 'r': return 17; case '5': return 18; case 't': return 19; case '6': return 20; case 'y': return 21;
        case '7': return 22; case 'u': return 23; case 'i': return 24; case '9': return 25; case 'o': return 26;
        case '0': return 27; case 'p': return 28;
        default: return -1;
    }
}
const int kFieldChar[7] = {0, 4, 7, 11, 13, 17, 19};
const int kFieldLen[7] = {3, 2, 3, 2, 3, 2, 3};
const int kFieldMax[7] = {127, 48, 127, 0, 127, 0, 127};

juce::String num(int v, int width) {
    if (v < 0) return juce::String::repeatedString(".", width);
    return juce::String(v).paddedLeft('0', width);
}
}  // namespace

PatternGrid::PatternGrid(MaxTrackerProcessor& p) : proc_(p) {
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(true);
    juce::GlyphArrangement ga;
    ga.addLineOfText(theme::mono(13.f), "0000000000", 0, 0);
    charW_ = juce::jmax(6.f, ga.getBoundingBox(0, -1, true).getWidth() / 10.f);
    refresh();
}

int PatternGrid::visibleTracks() const {
    const float w = float(getWidth() - rowNumW());
    return juce::jmax(1, int(w / (charW_ * float(trackChars()))));
}

juce::Rectangle<int> PatternGrid::fieldRect(int track, int field, int row) const {
    const float x0 = float(rowNumW()) + float(track - firstTrack_) * charW_ * float(trackChars()) + charW_ * 0.5f;
    const int x = int(x0 + charW_ * float(kFieldChar[field]));
    const int y = headerH() + (row - firstRow_) * rowH();
    return {x - 1, y, int(charW_ * float(kFieldLen[field])) + 2, rowH()};
}

bool PatternGrid::hitTest(juce::Point<int> p, Cursor& out) const {
    if (p.x < rowNumW() || p.y < headerH()) return false;
    const float tw = charW_ * float(trackChars());
    const int t = firstTrack_ + int(float(p.x - rowNumW()) / tw);
    if (t < 0 || t >= int(tracks_.size())) return false;
    const float inTrack = float(p.x - rowNumW()) - float(t - firstTrack_) * tw - charW_ * 0.5f;
    const int ch = int(inTrack / charW_);
    int f = 0;
    for (int i = 0; i < fieldCount(); ++i)
        if (ch >= kFieldChar[i] - 1) f = i;
    out.track = t;
    out.field = f;
    out.row = juce::jlimit(0, juce::jmax(0, pat_.length - 1), firstRow_ + (p.y - headerH()) / rowH());
    return true;
}

// ---- data ------------------------------------------------------------------------------------------------------------
void PatternGrid::refresh() {
    const auto& seq = proc_.sequencer();
    const int playPat = seq.playPattern.load(), playStep = seq.playStep.load();
    const bool playing = playPat >= 0;
    int want = proc_.patternParam()->get() - 1;
    if (followPlay && playing && proc_.songModeParam()->get()) want = playPat;
    const int ver = proc_.songVersion();
    if (ver != version_ || want != patIndex_) {
        proc_.read([&](const mt::Song& s) {
            patCount_ = int(s.patterns.size());
            const int pi = juce::jlimit(0, juce::jmax(0, patCount_ - 1), want);
            if (pi != patIndex_) { undo_.clear(); redo_.clear(); }
            patIndex_ = pi;
            pat_ = s.patterns[size_t(pi)];
            tracks_.clear();
            for (const auto& t : s.tracks) {
                TrackInfo ti;
                ti.name = util::utf8(t.name);
                ti.colour = juce::Colour(t.colour);
                ti.mute = t.mute;
                ti.solo = t.solo;
                ti.defaultInst = t.defaultInst;
                const auto* snd = t.defaultInst >= 1 ? &s.bank[size_t(t.defaultInst - 1)] : &t.own;
                ti.sound = (t.defaultInst >= 1 ? juce::String(t.defaultInst).paddedLeft('0', 2) + " " : juce::String()) + util::soundLabel(*snd);
                tracks_.push_back(ti);
            }
        });
        version_ = ver;
        cur_.track = juce::jlimit(0, juce::jmax(0, int(tracks_.size()) - 1), cur_.track);
        cur_.row = juce::jlimit(0, juce::jmax(0, pat_.length - 1), cur_.row);
        cur_.field = juce::jlimit(0, fieldCount() - 1, cur_.field);
        ensureVisible();
        repaint();
    }
    const int pr = playing && playPat == patIndex_ ? playStep : -1;
    if (pr != playRow_) {
        playRow_ = pr;
        if (followPlay && pr >= 0 && (pr < firstRow_ || pr >= firstRow_ + visibleRows()))
            firstRow_ = juce::jlimit(0, juce::jmax(0, pat_.length - visibleRows()), pr);
        repaint();
    }
}

void PatternGrid::showPattern(int index) {
    clearTyped();
    hasSel_ = false;
    proc_.patternParam()->setValueNotifyingHost(proc_.patternParam()->convertTo0to1(float(index + 1)));
    refresh();
}

// ---- painting --------------------------------------------------------------------------------------------------------
void PatternGrid::paint(juce::Graphics& g) {
    g.fillAll(theme::bg);
    const auto mono = theme::mono(13.f);
    const int vr = visibleRows(), vt = visibleTracks();
    const float tw = charW_ * float(trackChars());
    const auto sel = selection();

    // row numbers + row shading
    for (int i = 0; i <= vr; ++i) {
        const int row = firstRow_ + i;
        if (row >= pat_.length) break;
        const int y = headerH() + i * rowH();
        if (row % 16 == 0) g.setColour(theme::panel2.brighter(0.04f));
        else if (row % 4 == 0) g.setColour(theme::panel);
        else g.setColour(theme::bg);
        g.fillRect(0, y, getWidth(), rowH());
        if (row == playRow_) {
            g.setColour(theme::accent.withAlpha(0.22f));
            g.fillRect(0, y, getWidth(), rowH());
        }
        if (row == cur_.row) {
            g.setColour(juce::Colours::white.withAlpha(0.05f));
            g.fillRect(0, y, getWidth(), rowH());
        }
        g.setFont(mono);
        g.setColour(row % 4 == 0 ? theme::text : theme::dim);
        g.drawText(juce::String(row).paddedLeft('0', 3), 2, y, rowNumW() - 4, rowH(), juce::Justification::centredRight);
    }

    for (int ti = 0; ti < vt; ++ti) {
        const int t = firstTrack_ + ti;
        if (t >= int(tracks_.size())) break;
        const auto& info = tracks_[size_t(t)];
        const int x = rowNumW() + int(float(ti) * tw);
        const int w = int(tw);
        // header
        auto hdr = juce::Rectangle<int>(x, 0, w - 2, headerH() - 2);
        g.setColour(t == cur_.track ? theme::panel2.brighter(0.08f) : theme::panel);
        g.fillRect(hdr);
        g.setColour(info.colour);
        g.fillRect(hdr.removeFromTop(3));
        auto ms = hdr.removeFromRight(40).reduced(2, 6);
        auto mb = ms.removeFromLeft(18), sb = ms.withTrimmedLeft(2);
        g.setColour(info.mute ? theme::bad : theme::line);
        g.fillRoundedRectangle(mb.toFloat(), 2.f);
        g.setColour(info.solo ? theme::inst : theme::line);
        g.fillRoundedRectangle(sb.toFloat(), 2.f);
        g.setColour(info.mute ? juce::Colours::black : theme::dim);
        g.setFont(theme::ui(11.f, true));
        g.drawText("M", mb, juce::Justification::centred);
        g.setColour(info.solo ? juce::Colours::black : theme::dim);
        g.drawText("S", sb, juce::Justification::centred);
        g.setColour(info.colour);
        g.setFont(theme::ui(13.f, true));
        g.drawText(juce::String(t + 1).paddedLeft('0', 2) + " " + info.name, hdr.withTrimmedLeft(5).removeFromTop(19), juce::Justification::centredLeft, true);
        g.setColour(theme::dim);
        g.setFont(theme::ui(11.f));
        g.drawText(info.sound, hdr.withTrimmedLeft(5).withTrimmedTop(18), juce::Justification::centredLeft, true);
        // column separator
        g.setColour(theme::line);
        g.fillRect(x + w - 2, headerH(), 1, getHeight() - headerH());

        // cells
        g.setFont(mono);
        for (int i = 0; i <= vr; ++i) {
            const int row = firstRow_ + i;
            if (row >= pat_.length) break;
            const mt::Step* sp = pat_.get(t, row);
            if (!sp) continue;
            const auto& s = *sp;
            const bool inSel = hasSel_ && t >= sel.getX() && t < sel.getRight() && row >= sel.getY() && row < sel.getBottom();
            if (inSel) {
                auto r = fieldRect(t, 0, row).withRight(fieldRect(t, fieldCount() - 1, row).getRight());
                g.setColour(theme::accent.withAlpha(0.18f));
                g.fillRect(r);
            }
            for (int f = 0; f < fieldCount(); ++f) {
                auto r = fieldRect(t, f, row);
                juce::String txt;
                juce::Colour col = theme::dim.withAlpha(0.5f);
                switch (f) {
                    case Note:
                        if (s.note == mt::kNoteOff) { txt = "OFF"; col = theme::bad; }
                        else if (s.note >= 0) { txt = mt::noteName(s.note); col = s.chordN >= 2 ? theme::chord : theme::note; }
                        else if (s.hasDrums()) { txt = "DRM"; col = theme::drum; }
                        else txt = "...";
                        break;
                    case Ins: txt = num(s.inst, 2); if (s.inst >= 0) col = theme::inst; break;
                    case Vol: txt = num(s.vol, 3); if (s.vol >= 0) col = theme::vol; break;
                    case Fx1: txt = s.fx1[0] ? juce::String(s.fx1) : juce::String(".."); if (s.fx1[0]) col = theme::fx1; break;
                    case Fv1: txt = num(s.fv1, 3); if (s.fv1 >= 0) col = theme::fx1; break;
                    case Fx2: txt = s.fx2[0] ? juce::String(s.fx2) : juce::String(".."); if (s.fx2[0]) col = theme::fx2; break;
                    case Fv2: txt = num(s.fv2, 3); if (s.fv2 >= 0) col = theme::fx2; break;
                    default: break;
                }
                if (t == cur_.track && row == cur_.row && f == cur_.field) {
                    g.setColour(hasKeyboardFocus(true) ? theme::accent : theme::dim);
                    g.fillRect(r);
                    col = juce::Colours::black;
                    if (!typed_.empty() && f != Note) txt = juce::String(typed_).paddedRight(' ', kFieldLen[f]);
                }
                g.setColour(col);
                g.drawText(txt, r, juce::Justification::centred, false);
            }
        }
    }
    if (tracks_.size() > size_t(vt)) {
        g.setColour(theme::dim);
        g.setFont(theme::ui(11.f));
        g.drawText("TRACKS " + juce::String(firstTrack_ + 1) + "-" + juce::String(juce::jmin(int(tracks_.size()), firstTrack_ + vt)) + " OF " +
                       juce::String(tracks_.size()) + "  (TAB / SHIFT+TAB)",
                   getLocalBounds().removeFromBottom(14).withTrimmedRight(6), juce::Justification::centredRight);
    }
}

// ---- cursor ----------------------------------------------------------------------------------------------------------
juce::Rectangle<int> PatternGrid::selection() const {
    const int t0 = juce::jmin(anchor_.track, cur_.track), t1 = juce::jmax(anchor_.track, cur_.track);
    const int r0 = juce::jmin(anchor_.row, cur_.row), r1 = juce::jmax(anchor_.row, cur_.row);
    return {t0, r0, t1 - t0 + 1, r1 - r0 + 1};
}

void PatternGrid::ensureVisible() {
    const int vr = visibleRows(), vt = visibleTracks();
    if (cur_.row < firstRow_) firstRow_ = cur_.row;
    if (cur_.row >= firstRow_ + vr) firstRow_ = cur_.row - vr + 1;
    firstRow_ = juce::jlimit(0, juce::jmax(0, pat_.length - vr), firstRow_);
    if (cur_.track < firstTrack_) firstTrack_ = cur_.track;
    if (cur_.track >= firstTrack_ + vt) firstTrack_ = cur_.track - vt + 1;
    firstTrack_ = juce::jlimit(0, juce::jmax(0, int(tracks_.size()) - vt), firstTrack_);
}

void PatternGrid::moveCursor(int dRow, int dField, bool extend) {
    clearTyped();
    if (extend && !hasSel_) { anchor_ = cur_; hasSel_ = true; }
    if (!extend) hasSel_ = false;
    const int oldTrack = cur_.track;
    if (dRow != 0) {
        const int len = juce::jmax(1, pat_.length);
        cur_.row = ((cur_.row + dRow) % len + len) % len;  // wraps, as the app's cursor does
    }
    if (dField != 0) {
        int f = cur_.field + dField;
        if (f < 0) {
            if (cur_.track > 0) { --cur_.track; f = fieldCount() - 1; } else f = 0;
        } else if (f >= fieldCount()) {
            if (cur_.track + 1 < int(tracks_.size())) { ++cur_.track; f = 0; } else f = fieldCount() - 1;
        }
        cur_.field = f;
    }
    ensureVisible();
    repaint();
    if (cur_.track != oldTrack && onTrackChanged) onTrackChanged();
}

void PatternGrid::moveTrack(int d) {
    clearTyped();
    hasSel_ = false;
    const int n = int(tracks_.size());
    if (n == 0) return;
    cur_.track = ((cur_.track + d) % n + n) % n;
    ensureVisible();
    repaint();
    if (onTrackChanged) onTrackChanged();
}

// ---- editing ---------------------------------------------------------------------------------------------------------
void PatternGrid::pushUndo() {
    undo_.emplace_back(patIndex_, pat_);
    if (undo_.size() > 200) undo_.erase(undo_.begin());
    redo_.clear();
}

void PatternGrid::editSteps(const std::function<void(mt::Pattern&)>& fn, bool sounds) {
    pushUndo();
    const int pi = patIndex_;
    proc_.edit([&](mt::Song& s) {
        if (pi >= 0 && pi < int(s.patterns.size())) fn(s.patterns[size_t(pi)]);
    }, sounds);
    refresh();
}

void PatternGrid::undo() {
    if (undo_.empty()) return;
    auto [pi, p] = undo_.back();
    undo_.pop_back();
    redo_.emplace_back(patIndex_, pat_);
    proc_.edit([&](mt::Song& s) { if (pi < int(s.patterns.size())) s.patterns[size_t(pi)] = p; }, true);
    refresh();
    status("Undo");
}

void PatternGrid::redo() {
    if (redo_.empty()) return;
    auto [pi, p] = redo_.back();
    redo_.pop_back();
    undo_.emplace_back(patIndex_, pat_);
    proc_.edit([&](mt::Song& s) { if (pi < int(s.patterns.size())) s.patterns[size_t(pi)] = p; }, true);
    refresh();
    status("Redo");
}

void PatternGrid::enterNote(int midi) {
    if (cur_.track >= int(tracks_.size())) return;
    const int t = cur_.track, row = cur_.row;
    const int di = tracks_[size_t(t)].defaultInst;
    int slot = -1, vol = -1;
    editSteps([&](mt::Pattern& p) {
        auto& s = p.at(t, row);
        s.note = int16_t(midi);
        if (midi >= 0) {
            s.chordN = 0;
            s.chordSym.clear();
            if (s.inst < 0 && di >= 1) s.inst = int16_t(di);
            slot = s.inst >= 1 ? s.inst - 1 : -1;
            vol = s.vol;
        }
    }, midi >= 0 && di >= 1);
    if (midi >= 0 && !proc_.internalPlaying() && !proc_.hostPlaying()) proc_.previewNote(t, midi, slot, vol);
    moveCursor(stepJump, 0, false);
}

void PatternGrid::recordNote(int midi, int velocity) {
    if (cur_.track >= int(tracks_.size())) return;
    // while the sequencer plays, the note lands on the row that is playing (step record otherwise)
    const int t = cur_.track;
    const int row = playRow_ >= 0 ? playRow_ : cur_.row;
    const int di = tracks_[size_t(t)].defaultInst;
    editSteps([&](mt::Pattern& p) {
        if (row >= p.length) return;
        auto& s = p.at(t, row);
        s.note = int16_t(midi);
        s.vol = int16_t(juce::jlimit(1, 127, velocity));
        s.chordN = 0;
        s.chordSym.clear();
        if (s.inst < 0 && di >= 1) s.inst = int16_t(di);
    }, di >= 1);
    if (playRow_ < 0) moveCursor(stepJump, 0, false);
}

void PatternGrid::enterDigitOrLetter(juce::juce_wchar c) {
    const int f = cur_.field, t = cur_.track, row = cur_.row;
    if (f == Fx1 || f == Fx2) {
        if (!juce::CharacterFunctions::isLetterOrDigit(c)) return;
        typed_ += char(juce::CharacterFunctions::toUpperCase(c));
        if (typed_.size() < 2) { repaint(); return; }
        const std::string code = typed_.substr(0, 2);
        editSteps([&](mt::Pattern& p) {
            auto& s = p.at(t, row);
            char* dst = f == Fx1 ? s.fx1 : s.fx2;
            dst[0] = code[0]; dst[1] = code[1]; dst[2] = 0;
            auto& v = f == Fx1 ? s.fv1 : s.fv2;
            if (v < 0) v = 0;
        });
        clearTyped();
        cur_.field = f + 1;  // on to the value
        repaint();
        return;
    }
    if (!juce::CharacterFunctions::isDigit(c)) return;
    typed_ += char(c);
    const int value = juce::jmin(kFieldMax[f], std::stoi(typed_));
    const bool full = int(typed_.size()) >= kFieldLen[f];
    editSteps([&](mt::Pattern& p) {
        auto& s = p.at(t, row);
        const int v = f == Ins ? (value >= 1 ? value : -1) : value;
        if (f == Ins) s.inst = int16_t(v);
        else if (f == Vol) s.vol = int16_t(v);
        else if (f == Fv1) s.fv1 = int16_t(v);
        else if (f == Fv2) s.fv2 = int16_t(v);
    }, f == Ins);
    if (full) {
        clearTyped();
        moveCursor(stepJump, 0, false);
    } else {
        repaint();
    }
}

void PatternGrid::clearField(bool wholeStep) {
    const auto sel = hasSel_ ? selection() : juce::Rectangle<int>(cur_.track, cur_.row, 1, 1);
    const int f = cur_.field;
    editSteps([&](mt::Pattern& p) {
        for (int t = sel.getX(); t < sel.getRight(); ++t)
            for (int r = sel.getY(); r < sel.getBottom(); ++r) {
                if (t >= int(p.tracks.size()) || r >= p.length) continue;
                auto& s = p.at(t, r);
                if (wholeStep || hasSel_) { s = mt::Step{}; continue; }
                switch (f) {
                    case Note: s.note = mt::kNoteEmpty; s.chordN = 0; s.chordSym.clear(); s.drums.fill(0); break;
                    case Ins: s.inst = -1; break;
                    case Vol: s.vol = -1; break;
                    case Fx1: case Fv1: s.fx1[0] = s.fx1[1] = 0; s.fv1 = -1; break;
                    case Fx2: case Fv2: s.fx2[0] = s.fx2[1] = 0; s.fv2 = -1; break;
                    default: break;
                }
            }
    }, true);
    if (!hasSel_) moveCursor(stepJump, 0, false);
}

void PatternGrid::copySel(bool cut) {
    const auto sel = hasSel_ ? selection() : juce::Rectangle<int>(cur_.track, cur_.row, 1, 1);
    clip_.assign(size_t(sel.getWidth()), {});
    for (int t = 0; t < sel.getWidth(); ++t)
        for (int r = 0; r < sel.getHeight(); ++r)
            if (const auto* s = pat_.get(sel.getX() + t, sel.getY() + r)) clip_[size_t(t)].push_back(*s);
    status(juce::String(cut ? "Cut " : "Copied ") + juce::String(sel.getHeight()) + " steps x " + juce::String(sel.getWidth()) + " tracks");
    if (cut) {
        editSteps([&](mt::Pattern& p) {
            for (int t = sel.getX(); t < sel.getRight(); ++t)
                for (int r = sel.getY(); r < sel.getBottom(); ++r)
                    if (t < int(p.tracks.size()) && r < p.length) p.at(t, r) = mt::Step{};
        }, true);
    }
}

void PatternGrid::paste() {
    if (clip_.empty()) return;
    const int t0 = cur_.track, r0 = cur_.row;
    editSteps([&](mt::Pattern& p) {
        for (size_t t = 0; t < clip_.size(); ++t)
            for (size_t r = 0; r < clip_[t].size(); ++r) {
                const int tt = t0 + int(t), rr = r0 + int(r);
                if (tt < int(p.tracks.size()) && rr < p.length) p.at(tt, rr) = clip_[t][r];
            }
    }, true);
    status("Pasted");
}

void PatternGrid::transpose(int semis) {
    const auto sel = hasSel_ ? selection() : juce::Rectangle<int>(cur_.track, cur_.row, 1, 1);
    editSteps([&](mt::Pattern& p) {
        for (int t = sel.getX(); t < sel.getRight(); ++t)
            for (int r = sel.getY(); r < sel.getBottom(); ++r)
                if (t < int(p.tracks.size()) && r < p.length) {
                    auto& s = p.at(t, r);
                    if (s.note >= 0) s.note = int16_t(juce::jlimit(0, 127, s.note + semis));
                }
    });
    status("Transposed " + juce::String(semis > 0 ? "+" : "") + juce::String(semis));
}

void PatternGrid::insertGap(bool pull) {
    const int t = cur_.track, row = cur_.row;
    editSteps([&](mt::Pattern& p) {
        if (t >= int(p.tracks.size())) return;
        auto& col = p.tracks[size_t(t)];
        if (pull) {  // delete the step, pull the rest up
            col.erase(col.begin() + row);
            col.push_back(mt::Step{});
        } else {     // insert an empty step, push the rest down
            col.insert(col.begin() + row, mt::Step{});
            col.pop_back();
        }
    }, true);
}

// ---- input -----------------------------------------------------------------------------------------------------------
bool PatternGrid::keyPressed(const juce::KeyPress& k) {
    const auto mods = k.getModifiers();
    const bool cmd = mods.isCommandDown(), shift = mods.isShiftDown();
    const int code = k.getKeyCode();
    const juce::juce_wchar ch = k.getTextCharacter();

    if (cmd) {
        const auto lower = juce::CharacterFunctions::toLowerCase(juce::juce_wchar(code));
        if (lower == 'z') { shift ? redo() : undo(); return true; }
        if (lower == 'y') { redo(); return true; }
        if (lower == 'c') { copySel(false); return true; }
        if (lower == 'x') { copySel(true); return true; }
        if (lower == 'v') { paste(); return true; }
        if (lower == 'a') {
            anchor_ = {cur_.track, 0, 0};
            cur_.row = pat_.length - 1;
            hasSel_ = true;
            repaint();
            return true;
        }
        if (code == juce::KeyPress::upKey) { transpose(shift ? 12 : 1); return true; }
        if (code == juce::KeyPress::downKey) { transpose(shift ? -12 : -1); return true; }
        return false;
    }
    if (code == juce::KeyPress::upKey) { moveCursor(-1, 0, shift); return true; }
    if (code == juce::KeyPress::downKey) { moveCursor(1, 0, shift); return true; }
    if (code == juce::KeyPress::leftKey) {
        if (shift) { if (!hasSel_) { anchor_ = cur_; hasSel_ = true; } if (cur_.track > 0) --cur_.track; ensureVisible(); repaint(); }
        else moveCursor(0, -1, false);
        return true;
    }
    if (code == juce::KeyPress::rightKey) {
        if (shift) { if (!hasSel_) { anchor_ = cur_; hasSel_ = true; } if (cur_.track + 1 < int(tracks_.size())) ++cur_.track; ensureVisible(); repaint(); }
        else moveCursor(0, 1, false);
        return true;
    }
    if (code == juce::KeyPress::pageUpKey) { moveCursor(-juce::jmin(16, cur_.row == 0 ? 16 : cur_.row), 0, shift); return true; }
    if (code == juce::KeyPress::pageDownKey) { moveCursor(juce::jmin(16, juce::jmax(1, pat_.length - 1 - cur_.row)), 0, shift); return true; }
    if (code == juce::KeyPress::homeKey) { moveCursor(-cur_.row, 0, shift); return true; }
    if (code == juce::KeyPress::endKey) { moveCursor(pat_.length - 1 - cur_.row, 0, shift); return true; }
    if (code == juce::KeyPress::tabKey) { moveTrack(shift ? -1 : 1); return true; }
    if (code == juce::KeyPress::escapeKey) { hasSel_ = false; clearTyped(); repaint(); return true; }
    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) { clearField(shift); return true; }
    if (code == juce::KeyPress::insertKey) { insertGap(shift); return true; }
    if (code == juce::KeyPress::spaceKey) {
        if (proc_.internalPlaying()) proc_.setInternalPlaying(false);
        else proc_.setInternalPlaying(true, 0);
        return true;
    }
    if (ch == '[') { octave = juce::jmax(0, octave - 1); status("Octave " + juce::String(octave)); return true; }
    if (ch == ']') { octave = juce::jmin(8, octave + 1); status("Octave " + juce::String(octave)); return true; }

    if (cur_.field == Note) {
        if (ch == '1' || ch == '`' || ch == '=') { enterNote(mt::kNoteOff); return true; }
        const int semi = semitoneForKey(ch);
        if (semi >= 0) {
            enterNote(juce::jlimit(0, 127, (octave + 1) * 12 + semi));
            return true;
        }
        return false;
    }
    if (ch != 0 && juce::CharacterFunctions::isLetterOrDigit(ch)) {
        enterDigitOrLetter(ch);
        return true;
    }
    return false;
}

void PatternGrid::mouseDown(const juce::MouseEvent& e) {
    grabKeyboardFocus();
    clearTyped();
    // header: M / S buttons, or select the track
    if (e.y < headerH() && e.x >= rowNumW()) {
        const float tw = charW_ * float(trackChars());
        const int t = firstTrack_ + int(float(e.x - rowNumW()) / tw);
        if (t < 0 || t >= int(tracks_.size())) return;
        const int xr = rowNumW() + int(float(t - firstTrack_ + 1) * tw) - 2;
        if (e.x >= xr - 40 && e.y > 8 && e.y < headerH() - 6) {
            const bool mute = e.x < xr - 20;
            proc_.edit([&](mt::Song& s) {
                if (t >= s.trackCount()) return;
                if (mute) s.tracks[size_t(t)].mute = !s.tracks[size_t(t)].mute;
                else s.tracks[size_t(t)].solo = !s.tracks[size_t(t)].solo;
            });
            refresh();
            return;
        }
        if (t != cur_.track) {
            cur_.track = t;
            if (onTrackChanged) onTrackChanged();
            repaint();
        }
        return;
    }
    Cursor c;
    if (!hitTest(e.getPosition(), c)) return;
    const int oldTrack = cur_.track;
    if (e.mods.isShiftDown()) {
        if (!hasSel_) { anchor_ = cur_; hasSel_ = true; }
    } else {
        hasSel_ = false;
        anchor_ = c;
    }
    cur_ = c;
    repaint();
    if (cur_.track != oldTrack && onTrackChanged) onTrackChanged();
}

void PatternGrid::mouseDrag(const juce::MouseEvent& e) {
    Cursor c;
    if (!hitTest(e.getPosition(), c)) return;
    if (c.track != cur_.track || c.row != cur_.row) {
        hasSel_ = true;
        cur_ = c;
        ensureVisible();
        repaint();
    }
}

void PatternGrid::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    if (e.mods.isShiftDown() || std::abs(w.deltaX) > std::abs(w.deltaY)) {
        const float d = std::abs(w.deltaX) > std::abs(w.deltaY) ? w.deltaX : w.deltaY;
        firstTrack_ = juce::jlimit(0, juce::jmax(0, int(tracks_.size()) - visibleTracks()), firstTrack_ + (d < 0 ? 1 : -1));
    } else {
        const int rows = juce::jmax(1, int(std::abs(w.deltaY) * 12.f));
        firstRow_ = juce::jlimit(0, juce::jmax(0, pat_.length - visibleRows()), firstRow_ + (w.deltaY < 0 ? rows : -rows));
    }
    repaint();
}
