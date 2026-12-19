#include "PatternGrid.h"

#include "FxInfo.h"
#include "lanetools.hpp"
#include "Theme.h"
#include "Util.h"

namespace syn = maxdesk::synth;

std::vector<PatternGrid::ClipTrack> PatternGrid::clip_;
std::optional<mt::Track> PatternGrid::trackClip_;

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
using F = PatternGrid::Field;
bool isAuto(int f) { return f >= F::Au0 && f < F::NumFields; }
bool isFxCmd(int f) { return f == F::Fx1 || f == F::Fx2 || f == F::Fx3 || f == F::Fx4; }
bool isFxVal(int f) { return f == F::Fv1 || f == F::Fv2 || f == F::Fv3 || f == F::Fv4; }
bool isFx(int f) { return isFxCmd(f) || isFxVal(f); }
int fxIdx(int f) { return (f - F::Fx1) / 2; }   // FX lane 0..3 of a command or value field
int cmdOf(int f) { return isFxVal(f) ? f - 1 : f; }  // a value field's command field (the lane's header)
// the lane id the lane tools use (lanetools.hpp)
int toolLane(int f) {
    if (f == F::Note) return mt::lanes::Note;
    if (f == F::Ins) return mt::lanes::Ins;
    if (f == F::Vol) return mt::lanes::Vol;
    if (isFx(f)) return mt::lanes::fxLane(fxIdx(f));
    return mt::lanes::autoLane(f - F::Au0);
}
juce::Colour fxColour(int f) { const int i = fxIdx(f); return i == 0 ? theme::fx1 : i == 1 ? theme::fx2 : i == 2 ? theme::fx1.withRotatedHue(0.08f) : theme::fx2.withRotatedHue(-0.06f); }
int fieldMax(int f) { return f == F::Ins ? 48 : 127; }
// what can be pasted into what: note, instrument, FX command, or a 0..127 value
int fieldKind(int f) {
    if (f == F::Note) return 0;
    if (f == F::Ins) return 1;
    if (isFxCmd(f)) return 2;
    return 3;
}
int getNum(const mt::Step& s, int f) {
    switch (f) {
        case F::Vol: return s.vol;
        case F::Ins: return s.inst;
        default: return isFxVal(f) ? s.fxVal(fxIdx(f)) : isAuto(f) ? s.au[size_t(f - F::Au0)] : -1;
    }
}
void setNum(mt::Step& s, int f, int v) {
    const auto x = int16_t(v < 0 ? -1 : juce::jlimit(0, fieldMax(f), v));
    switch (f) {
        case F::Vol: s.vol = x; break;
        case F::Ins: s.inst = int16_t(v >= 1 ? juce::jlimit(1, 48, v) : -1); break;
        default:
            if (isFxVal(f)) s.fxVal(fxIdx(f)) = x;
            else if (isAuto(f)) s.au[size_t(f - F::Au0)] = x;
            break;
    }
}
void clearOne(mt::Step& s, int f) {
    switch (f) {
        case F::Note: s.note = mt::kNoteEmpty; s.chordN = 0; s.chordSym.clear(); s.drums.fill(0); break;
        default:
            if (isFxCmd(f)) { char* c = s.fxCode(fxIdx(f)); c[0] = c[1] = 0; }
            else setNum(s, f, -1);
            break;
    }
}
void copyOne(mt::Step& d, const mt::Step& s, int fd, int fs) {
    if (fieldKind(fd) != fieldKind(fs)) return;
    switch (fieldKind(fd)) {
        case 0: d.note = s.note; d.chord = s.chord; d.chordN = s.chordN; d.chordSym = s.chordSym; d.drums = s.drums; break;
        case 1: d.inst = s.inst; break;
        case 2: {
            const char* src = s.fxCode(fxIdx(fs));
            char* dst = d.fxCode(fxIdx(fd));
            dst[0] = src[0]; dst[1] = src[1]; dst[2] = 0;
            break;
        }
        default: setNum(d, fd, getNum(s, fs)); break;
    }
}
const char* fxOf(const mt::Step& s, int f) { return s.fxCode(fxIdx(f)); }
int fxValOf(const mt::Step& s, int f) { return s.fxVal(fxIdx(f)); }

juce::String num(int v, int width) {
    if (v < 0) return juce::String::repeatedString(".", width);
    return juce::String(v).paddedLeft('0', width);
}
juce::String laneName(int f) {
    switch (f) {
        case F::Note: return "NOTE";
        case F::Ins: return "INS";
        case F::Vol: return "VOL";
        default: return isFx(f) ? "FX" + juce::String(fxIdx(f) + 1) : "A" + juce::String(f - F::Au0 + 1);
    }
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

// ---- layout ----------------------------------------------------------------------------------------------------------
std::vector<int> PatternGrid::fieldsOf(int t) const {
    std::vector<int> f{Note, Ins, Vol};
    for (int i = 0; i < fxShown(); ++i) { f.push_back(Fx1 + 2 * i); f.push_back(Fv1 + 2 * i); }
    for (int k = 0; k < laneCount(t); ++k) f.push_back(Au0 + k);
    return f;
}
bool PatternGrid::hasField(int t, int f) const { return fieldIndex(t, f) >= 0; }
int PatternGrid::fieldIndex(int t, int f) const {
    const auto fs = fieldsOf(t);
    for (size_t i = 0; i < fs.size(); ++i)
        if (fs[i] == f) return int(i);
    return -1;
}
int PatternGrid::fieldChar(int f) const {
    if (f == Note) return 0;
    if (f == Ins) return 4;
    if (f == Vol) return 7;
    if (isFxCmd(f)) return 11 + 6 * fxIdx(f);
    if (isFxVal(f)) return 13 + 6 * fxIdx(f);
    const int k = f - Au0 - (single_ ? firstLane_ : 0);  // the 1-track view scrolls its lanes
    return baseEnd() + 1 + laneStride() * k;
}
int PatternGrid::fieldLen(int f) { return f == Note || f == Vol || isFxVal(f) || f >= Au0 ? 3 : 2; }

int PatternGrid::lanesFit(int t) const {
    if (!single_ || t != 0) return laneCount(t);
    const int chars = int(float(getWidth() - rowNumW()) / charW_) - baseEnd() - 4;
    return juce::jmax(1, juce::jmin(laneCount(t), chars / laneStride()));
}
int PatternGrid::trackChars(int t) const {
    if (single_ && t == 0) return juce::jmax(baseEnd() + 2 + laneStride() * lanesFit(t), int(float(getWidth() - rowNumW()) / charW_) - 1);
    return baseEnd() + 2 + laneStride() * laneCount(t);
}

float PatternGrid::trackX(int t) const {
    float x = float(rowNumW());
    for (int i = firstTrack_; i < t; ++i) x += charW_ * float(trackChars(i));
    return x;
}

int PatternGrid::visibleTracks() const {
    const float w = float(getWidth() - rowNumW());
    float x = 0;
    int n = 0;
    for (int t = firstTrack_; t < int(tracks_.size()); ++t) {
        x += charW_ * float(trackChars(t));
        if (x > w && n > 0) break;
        ++n;
    }
    return juce::jmax(1, n);
}

juce::Rectangle<int> PatternGrid::fieldRect(int track, int field, int row) const {
    const float x0 = trackX(track) + charW_ * 0.5f;
    const int x = int(x0 + charW_ * float(fieldChar(field)));
    const int y = headerH() + (row - firstRow_) * rowH();
    if (single_ && field >= Au0)  // the 1-track view: wider lane columns, the value centred
        return {x - 1 - int(charW_), y, int(charW_ * float(laneStride() - 1)) + 2, rowH()};
    return {x - 1, y, int(charW_ * float(fieldLen(field))) + 2, rowH()};
}

int PatternGrid::trackAt(int x) const {
    if (x < rowNumW()) return -1;
    float tx = float(rowNumW());
    for (int t = firstTrack_; t < int(tracks_.size()); ++t) {
        const float w = charW_ * float(trackChars(t));
        if (float(x) < tx + w) return t;
        tx += w;
    }
    return -1;
}

int PatternGrid::fieldAt(int t, int x) const {
    const float inTrack = float(x) - trackX(t) - charW_ * 0.5f;
    const int ch = int(std::floor(inTrack / charW_));
    int f = Note;
    for (int fi : fieldsOf(t))
        if (laneShown(t, fi) && ch >= fieldChar(fi) - 1) f = fi;
    return f;
}

bool PatternGrid::hitTest(juce::Point<int> p, Cursor& out) const {
    if (p.x < rowNumW() || p.y < headerH()) return false;
    const int t = trackAt(p.x);
    if (t < 0) return false;
    out.track = t;
    out.field = fieldAt(t, p.x);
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
            const bool wasSingle = single_;
            single_ = s.single();
            if (single_ != wasSingle) firstLane_ = 0;
            patCount_ = int(s.patterns.size());
            const int pi = juce::jlimit(0, juce::jmax(0, patCount_ - 1), want);
            if (pi != patIndex_) { undo_.clear(); redo_.clear(); }
            patIndex_ = pi;
            pat_ = s.patterns[size_t(pi)];
            tracks_.clear();
            for (int t = 0; t < s.trackCount(); ++t) {
                const auto& tr = s.tracks[size_t(t)];
                TrackInfo ti;
                ti.name = util::utf8(tr.name);
                ti.colour = juce::Colour(tr.colour);
                ti.mute = tr.mute;
                ti.solo = tr.solo;
                ti.defaultInst = tr.defaultInst;
                const auto& snd = s.trackSound(t);
                ti.sound = (tr.defaultInst >= 1 ? juce::String(tr.defaultInst).paddedLeft('0', 2) + " " : juce::String()) + util::soundLabel(snd);
                const auto* spec = !tr.ext.enabled && snd.isSynthEngine() ? syn::engine(snd.engine) : nullptr;
                if (spec) ti.engine = snd.engine;
                ti.ext = tr.ext.enabled;
                ti.reach = tr.ext.reach;
                ti.midiChannel = tr.midiChannel;
                if (ti.ext) {
                    ti.sound = "EXT > " + (tr.ext.fxName.empty() ? juce::String("NEXT PLUG-IN") : util::utf8(tr.ext.fxName).toUpperCase()) +
                               " (CH " + juce::String(tr.midiChannel) + ")";
                    for (const auto& ep : tr.ext.params) ti.extNames.push_back(ep.name);
                }
                for (size_t k = 0; k < tr.autoParams.size() && k < size_t(mt::kAutoLanes); ++k) {
                    Lane l;
                    l.id = tr.autoParams[k];
                    l.param = spec ? spec->index(l.id) : -1;
                    const auto host = "Reaper parameter T" + juce::String(t + 1).paddedLeft('0', 2) + " A" + juce::String(int(k) + 1);
                    if (l.param >= 0) {
                        const auto& p = spec->params[size_t(l.param)];
                        l.label = util::utf8(p.label).toUpperCase();
                        l.tip = "A" + juce::String(int(k) + 1) + ": " + l.label + " on " + util::engineLabel(snd.engine) +
                                (tr.defaultInst >= 1 ? " (slot " + juce::String(tr.defaultInst).paddedLeft('0', 2) + ")" : juce::String(" (track sound)")) +
                                ". Values 000-127 sweep its range. Also " + host + ". Right-click for more.";
                    } else if (const int ei = mt::extParamIndex(l.id); ei >= 0 && tr.ext.enabled) {
                        l.label = util::utf8(s.laneLabel(t, int(k))).toUpperCase();
                        const auto& ep = ei < int(tr.ext.params.size()) ? tr.ext.params[size_t(ei)] : mt::ExtParam{};
                        l.tip = "A" + juce::String(int(k) + 1) + ": " + l.label + " on " + util::utf8(tr.ext.fxName.empty() ? "the next plug-in" : tr.ext.fxName) +
                                " (" + mt::extKindName(ep.kind) + (ep.kind == mt::ExtParam::CC || ep.kind == mt::ExtParam::CC14 || ep.kind == mt::ExtParam::NRPN
                                                                      ? " " + juce::String(ep.number) : juce::String()) +
                                " on channel " + juce::String(tr.midiChannel) + "). Values 000-127 sweep it. Also " + host + ".";
                    } else {
                        l.label = l.id.empty() ? juce::String("--") : util::utf8(l.id).toUpperCase();
                        l.tip = "A" + juce::String(int(k) + 1) + ": " + (l.id.empty() ? juce::String("no parameter") : l.label + " is not a parameter of this sound") +
                                ". Right-click the lane name to pick one.";
                    }
                    if (pat_.curve(t, int(k))) {
                        l.label << "~";
                        l.tip << " A curve plays on this lane in this pattern (AUTOMATION box); its step values are ignored.";
                    }
                    ti.lanes.push_back(l);
                }
                tracks_.push_back(ti);
            }
        });
        version_ = ver;
        cur_.track = juce::jlimit(0, juce::jmax(0, int(tracks_.size()) - 1), cur_.track);
        cur_.row = juce::jlimit(0, juce::jmax(0, pat_.length - 1), cur_.row);
        if (!hasField(cur_.track, cur_.field)) cur_.field = fieldsOf(cur_.track).back();
        if (!hasField(anchor_.track, anchor_.field) || anchor_.track >= int(tracks_.size())) hasSel_ = false;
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
        const int x = int(trackX(t));
        const int w = int(charW_ * float(trackChars(t)));
        const auto fields = fieldsOf(t);
        const mt::Step* curStep = pat_.get(t, cur_.row);

        // header: name, sound, M / S
        auto hdr = juce::Rectangle<int>(x, 0, w - 2, headerH() - 2);
        const bool wholeTrackSel = hasSel_ && inSelection(t, fields.front(), 0) && inSelection(t, fields.back(), pat_.length - 1) &&
                                   selection().r0 == 0 && selection().r1 == pat_.length - 1;
        g.setColour(t == cur_.track ? theme::panel2.brighter(0.08f) : theme::panel);
        g.fillRect(hdr);
        if (wholeTrackSel) {
            g.setColour(theme::accent.withAlpha(0.14f));
            g.fillRect(hdr);
        }
        g.setColour(info.colour);
        g.fillRect(hdr.removeFromTop(3));
        auto top = hdr.removeFromTop(laneRowY() - 3);
        auto ms = top.removeFromRight(40).reduced(2, 6);
        auto mb = ms.removeFromLeft(18), sb = ms.withTrimmedLeft(2);
        g.setColour(info.mute ? theme::bad : theme::panel2);
        g.fillRoundedRectangle(mb.toFloat(), 2.f);
        g.setColour(info.solo ? theme::inst : theme::panel2);
        g.fillRoundedRectangle(sb.toFloat(), 2.f);
        g.setColour(info.mute ? juce::Colours::black : theme::dim);
        g.setFont(theme::ui(11.f, true));
        g.drawText("M", mb, juce::Justification::centred);
        g.setColour(info.solo ? juce::Colours::black : theme::dim);
        g.drawText("S", sb, juce::Justification::centred);
        g.setColour(theme::readable(info.colour, theme::panel));
        g.setFont(theme::ui(13.f, true));
        g.drawText(juce::String(t + 1).paddedLeft('0', 2) + " " + info.name, top.withTrimmedLeft(5).removeFromTop(19), juce::Justification::centredLeft, true);
        g.setColour(theme::dim);
        g.setFont(theme::ui(11.f));
        g.drawText(info.sound, top.withTrimmedLeft(5).withTrimmedTop(18), juce::Justification::centredLeft, true);

        // lane names (click = select the lane, right-click = its menu)
        const int ly = laneRowY(), lh = headerH() - 2 - laneRowY();
        g.setColour(theme::bg.withAlpha(0.6f));
        g.fillRect(x, ly, w - 2, lh);
        for (int f : fields) {
            if (isFxVal(f) || !laneShown(t, f)) continue;  // the FX header spans its value lane too
            auto r = fieldRect(t, f, firstRow_).withY(ly).withHeight(lh);
            if (isFxCmd(f)) r = r.withRight(fieldRect(t, f + 1, firstRow_).getRight());
            if (isAuto(f)) r = r.withX(r.getX() - (single_ ? int(charW_) : 0)).withWidth(int(charW_ * float(laneStride())) - 1);
            juce::String label = laneName(f);
            juce::Colour col = theme::dim;
            if (isFxCmd(f)) {
                col = fxColour(f);
                // the command on the cursor's row, by name: what this FX lane is doing there
                if (curStep)
                    if (const char* code = fxOf(*curStep, f); code[0]) {
                        const auto* c = fxinfo::find(code);
                        label = c ? juce::String(c->label) : juce::String(code).substring(0, 2) + "?";
                    }
            } else if (isAuto(f)) {
                const auto& l = info.lanes[size_t(f - Au0)];
                label = l.label;
                col = l.param >= 0 ? theme::autoLane : theme::dim;
            } else if (f == Ins) {
                col = theme::inst;
            } else if (f == Vol) {
                col = theme::vol;
            } else {
                col = theme::note;
            }
            const bool curLane = t == cur_.track && (cur_.field == f || (isFxCmd(f) && cur_.field == f + 1));
            if (curLane) {
                g.setColour(col.withAlpha(0.18f));
                g.fillRect(r);
            }
            g.setColour(col);
            g.setFont(theme::ui(single_ ? 9.5f : 10.f, true));
            if (single_ && isAuto(f)) {  // the 1-track view: the lane number, then the parameter's full name over 3 lines
                g.setColour(col.withAlpha(0.6f));
                g.drawText("A" + juce::String(f - Au0 + 1), r.removeFromTop(12), juce::Justification::centred);
                g.setColour(col);
                g.drawFittedText(label, r.reduced(1, 1), juce::Justification::centredTop, 4, 0.92f);
            } else {
                g.drawFittedText(label, r.reduced(0, 1), juce::Justification::centred, single_ ? 3 : 1, 0.55f);
            }
        }
        // the 1-track view scrolls its lanes: arrows when some are off to a side
        if (single_ && t == 0 && laneCount(t) > lanesFit(t)) {
            g.setColour(theme::autoLane);
            g.setFont(theme::ui(11.f, true));
            g.drawText(juce::String(firstLane_ > 0 ? "<" : " ") + " A" + juce::String(firstLane_ + 1) + "-A" +
                           juce::String(juce::jmin(laneCount(t), firstLane_ + lanesFit(t))) + " OF " + juce::String(laneCount(t)) +
                           (firstLane_ + lanesFit(t) < laneCount(t) ? " >" : "  ") + "  (SHIFT+WHEEL)",
                       juce::Rectangle<int>(x, 22, w - 46, 18), juce::Justification::centredRight);
        }
        // "+" adds an automation lane (a synth engine's knobs, or the external plug-in's parameters)
        if ((!info.engine.empty() || info.ext) && laneCount(t) < mt::kAutoLanes) {
            const auto r = juce::Rectangle<int>(x + w - 2 - int(charW_ * 1.6f), ly, int(charW_ * 1.5f), lh);
            g.setColour(theme::autoLane.withAlpha(0.8f));
            g.setFont(theme::ui(12.f, true));
            g.drawText("+", r, juce::Justification::centred);
        }

        // column separator
        g.setColour(theme::line);
        g.fillRect(x + w - 2, headerH(), 1, getHeight() - headerH());
        if (laneCount(t) > 0) {  // a hairline before the automation lanes
            g.setColour(theme::line.withAlpha(0.6f));
            const int ax = int(trackX(t) + charW_ * 0.5f + charW_ * float(baseEnd() + 1)) - int(charW_ * 0.5f);
            g.fillRect(ax, headerH(), 1, getHeight() - headerH());
        }

        // cells
        g.setFont(mono);
        for (int i = 0; i <= vr; ++i) {
            const int row = firstRow_ + i;
            if (row >= pat_.length) break;
            const mt::Step* sp = pat_.get(t, row);
            if (!sp) continue;
            const auto& s = *sp;
            for (int f : fields) {
                if (!laneShown(t, f)) continue;
                auto r = fieldRect(t, f, row);
                if (inSelection(t, f, row)) {
                    g.setColour(theme::accent.withAlpha(0.2f));
                    g.fillRect(r.expanded(int(charW_ * 0.5f), 0).withTrimmedLeft(int(charW_ * 0.5f) - 1));
                }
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
                    case Fx1: case Fx2: case Fx3: case Fx4: {
                        const char* code = fxOf(s, f);
                        txt = code[0] ? juce::String(code).substring(0, 2) : juce::String("..");
                        if (code[0]) {
                            const auto* c = fxinfo::find(code);
                            col = fxColour(f);
                            if (!c || !c->plays) col = col.withAlpha(0.45f);  // kept for the app, not played here
                        }
                        break;
                    }
                    case Fv1: case Fv2: case Fv3: case Fv4: {
                        const int v = fxValOf(s, f);
                        txt = num(v, 3);
                        if (v >= 0) col = fxColour(f);
                        break;
                    }
                    default: {
                        const int v = s.au[size_t(f - Au0)];
                        txt = num(v, 3);
                        if (v >= 0) col = theme::autoLane;
                        break;
                    }
                }
                if (t == cur_.track && row == cur_.row && f == cur_.field) {
                    g.setColour(hasKeyboardFocus(true) ? theme::accent : theme::dim);
                    g.fillRect(r);
                    col = juce::Colours::black;
                    if (!typed_.empty() && f != Note) txt = juce::String(typed_).paddedRight(' ', fieldLen(f));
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

juce::String PatternGrid::getTooltip() {
    const auto p = getMouseXYRelative();
    const int t = trackAt(p.x);
    if (t < 0) return {};
    const auto& info = tracks_[size_t(t)];
    if (p.y < laneRowY())
        return "Click: select the whole track (then copy / cut / paste). Right-click: track menu (copy, paste, sound + settings, automation lanes)";
    const int f = fieldAt(t, p.x);
    if (p.y < headerH()) {
        const int x = int(trackX(t)), w = int(charW_ * float(trackChars(t)));
        if ((!info.engine.empty() || info.ext) && laneCount(t) < mt::kAutoLanes && p.x >= x + w - 2 - int(charW_ * 1.6f))
            return info.ext ? "Add an automation lane: pick a parameter of the plug-in this track plays (read from Reaper)"
                            : "Add an automation lane: pick a parameter of this track's sound";
        if (isAuto(f)) return info.lanes[size_t(f - Au0)].tip + " Right-click: lane tools, curves, the plug-in's parameters, MAX49 controls.";
        if (isFx(f)) {
            juce::String s = laneName(f) + " lane: the name shows the command on the cursor's row. Right-click the name for the lane tools and "
                             "the plug-in's own parameters; right-click a cell to pick a command.";
            if (const auto* st = pat_.get(t, cur_.row); st && fxOf(*st, f)[0]) s = laneName(f) + " (row " + juce::String(cur_.row) + "): " + fxinfo::describe(fxOf(*st, f), fxValOf(*st, f));
            return s;
        }
        return laneName(f) + " lane. Click: select it for the whole pattern. Right-click: lane menu";
    }
    Cursor c;
    if (!hitTest(p, c)) return {};
    const auto* st = pat_.get(c.track, c.row);
    if (!st) return {};
    if (isFx(c.field) && fxOf(*st, c.field)[0])
        return fxinfo::describe(fxOf(*st, c.field), fxValOf(*st, c.field));
    if (isAuto(c.field)) {
        const auto& l = info.lanes[size_t(c.field - Au0)];
        const int v = st->au[size_t(c.field - Au0)];
        if (v >= 0 && l.param >= 0)
            if (const auto* spec = syn::engine(info.engine)) {
                const auto& pp = spec->params[size_t(l.param)];
                return l.label + " = " + util::utf8(syn::display(pp, syn::fromNorm(pp, v / 127.0)));
            }
    }
    return {};
}

void PatternGrid::describeCursor() {
    const auto* st = pat_.get(cur_.track, cur_.row);
    if (!st || cur_.track >= int(tracks_.size())) return;
    const int f = cur_.field;
    if (isFx(f) && fxOf(*st, f)[0]) {
        status(laneName(f) + ": " + fxinfo::describe(fxOf(*st, f), fxValOf(*st, f)));
    } else if (isAuto(f)) {
        const auto& l = tracks_[size_t(cur_.track)].lanes[size_t(f - Au0)];
        juce::String s = "A" + juce::String(f - Au0 + 1) + ": " + l.label;
        const int v = st->au[size_t(f - Au0)];
        if (v >= 0 && l.param >= 0)
            if (const auto* spec = syn::engine(tracks_[size_t(cur_.track)].engine)) {
                const auto& pp = spec->params[size_t(l.param)];
                s << " = " << util::utf8(syn::display(pp, syn::fromNorm(pp, v / 127.0))) << "  (" << v << ")";
            }
        status(s);
    }
}

// ---- cursor and selection --------------------------------------------------------------------------------------------
PatternGrid::Sel PatternGrid::selection() const {
    int ta = anchor_.track, ia = juce::jmax(0, fieldIndex(anchor_.track, anchor_.field));
    int tc = cur_.track, ic = juce::jmax(0, fieldIndex(cur_.track, cur_.field));
    if (tc < ta || (tc == ta && ic < ia)) { std::swap(ta, tc); std::swap(ia, ic); }
    return {ta, ia, tc, ic, juce::jmin(anchor_.row, cur_.row), juce::jmax(anchor_.row, cur_.row)};
}

bool PatternGrid::inSelection(int t, int f, int row) const {
    if (!hasSel_) return false;
    const auto s = selection();
    if (row < s.r0 || row > s.r1 || t < s.t0 || t > s.t1) return false;
    const int fi = fieldIndex(t, f);
    if (fi < 0) return false;
    if (t == s.t0 && fi < s.i0) return false;
    if (t == s.t1 && fi > s.i1) return false;
    return true;
}

void PatternGrid::forEachSelected(const std::function<void(int, int, int)>& fn) const {
    if (!hasSel_) {
        fn(cur_.track, cur_.field, cur_.row);
        return;
    }
    const auto s = selection();
    for (int t = s.t0; t <= s.t1; ++t) {
        const auto fs = fieldsOf(t);
        for (int i = 0; i < int(fs.size()); ++i) {
            if ((t == s.t0 && i < s.i0) || (t == s.t1 && i > s.i1)) continue;
            for (int r = s.r0; r <= s.r1; ++r) fn(t, fs[size_t(i)], r);
        }
    }
}

void PatternGrid::selectTrack(int t, bool extend) {
    clearTyped();
    const int last = juce::jmax(0, pat_.length - 1);
    const int from = extend && hasSel_ ? anchor_.track : (extend ? cur_.track : t);
    const int lo = juce::jmin(from, t), hi = juce::jmax(from, t);
    anchor_ = {lo, Note, 0};
    const int oldTrack = cur_.track;
    cur_ = {hi, fieldsOf(hi).back(), last};
    if (t < hi) cur_.track = hi;  // the cursor sits at the far corner
    hasSel_ = true;
    ensureVisible();
    repaint();
    if (cur_.track != oldTrack && onTrackChanged) onTrackChanged();
    status(lo == hi ? "Track " + juce::String(t + 1) + " selected: Cmd+C copy, Cmd+X cut, Cmd+V paste, Del clear"
                    : "Tracks " + juce::String(lo + 1) + "-" + juce::String(hi + 1) + " selected");
}

void PatternGrid::selectLane(int t, int f, bool extend) {
    clearTyped();
    const int last = juce::jmax(0, pat_.length - 1);
    const int oldTrack = cur_.track;
    if (!(extend && hasSel_)) anchor_ = {t, f, 0};
    anchor_.row = 0;
    cur_ = {t, f, last};
    hasSel_ = true;
    ensureVisible();
    repaint();
    if (cur_.track != oldTrack && onTrackChanged) onTrackChanged();
    status(laneName(f) + (isAuto(f) && f - Au0 < laneCount(t) ? " " + tracks_[size_t(t)].lanes[size_t(f - Au0)].label : juce::String()) +
           " lane of track " + juce::String(t + 1) + " selected: Cmd+C copy, Cmd+V paste (into any lane of the same kind), Cmd+I interpolate");
}

void PatternGrid::ensureVisible() {
    const int vr = visibleRows();
    if (cur_.row < firstRow_) firstRow_ = cur_.row;
    if (cur_.row >= firstRow_ + vr) firstRow_ = cur_.row - vr + 1;
    firstRow_ = juce::jlimit(0, juce::jmax(0, pat_.length - vr), firstRow_);
    if (single_ && cur_.track == 0 && isAuto(cur_.field)) {  // the 1-track view: the cursor's lane scrolls into view
        const int k = cur_.field - Au0, fit = lanesFit(0);
        if (k < firstLane_) firstLane_ = k;
        if (k >= firstLane_ + fit) firstLane_ = k - fit + 1;
    }
    firstLane_ = juce::jlimit(0, juce::jmax(0, laneCount(0) - lanesFit(0)), firstLane_);
    if (cur_.track < firstTrack_) firstTrack_ = cur_.track;
    while (firstTrack_ < cur_.track && cur_.track >= firstTrack_ + visibleTracks()) ++firstTrack_;
    // no empty space at the right when there are tracks to the left to show
    while (firstTrack_ > 0) {
        float w = 0;
        for (int t = firstTrack_ - 1; t < int(tracks_.size()); ++t) w += charW_ * float(trackChars(t));
        if (w > float(getWidth() - rowNumW())) break;
        --firstTrack_;
    }
    firstTrack_ = juce::jlimit(0, juce::jmax(0, int(tracks_.size()) - 1), firstTrack_);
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
        auto fs = fieldsOf(cur_.track);
        int i = fieldIndex(cur_.track, cur_.field) + dField;
        if (i < 0) {
            if (cur_.track > 0) { --cur_.track; cur_.field = fieldsOf(cur_.track).back(); }
            else cur_.field = fs.front();
        } else if (i >= int(fs.size())) {
            if (cur_.track + 1 < int(tracks_.size())) { ++cur_.track; cur_.field = Note; }
            else cur_.field = fs.back();
        } else {
            cur_.field = fs[size_t(i)];
        }
    }
    ensureVisible();
    repaint();
    describeCursor();
    if (cur_.track != oldTrack && onTrackChanged) onTrackChanged();
}

void PatternGrid::moveTrack(int d) {
    clearTyped();
    hasSel_ = false;
    const int n = int(tracks_.size());
    if (n == 0) return;
    cur_.track = ((cur_.track + d) % n + n) % n;
    if (!hasField(cur_.track, cur_.field)) cur_.field = fieldsOf(cur_.track).back();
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

void PatternGrid::editSteps(const std::function<void(mt::Pattern&)>& fn, bool sounds, bool undo) {
    if (undo) pushUndo();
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

void PatternGrid::recordAutomation(int track, int lane, int value) {
    refresh();  // the lane may have just been added
    if (track < 0 || track >= int(tracks_.size()) || lane < 0 || lane >= laneCount(track)) return;
    const int row = playRow_ >= 0 ? playRow_ : cur_.row;
    // one undo step per gesture, not per tick of the knob
    const auto now = juce::Time::getMillisecondCounter();
    const bool undo = now - lastRecUndo_ > 1500;
    lastRecUndo_ = now;
    editSteps([&](mt::Pattern& p) {
        if (track < int(p.tracks.size()) && row < p.length) p.at(track, row).au[size_t(lane)] = int16_t(juce::jlimit(0, 127, value));
    }, false, undo);
}

void PatternGrid::enterDigitOrLetter(juce::juce_wchar c) {
    const int f = cur_.field, t = cur_.track, row = cur_.row;
    if (isFxCmd(f)) {
        if (!juce::CharacterFunctions::isLetterOrDigit(c)) return;
        typed_ += char(juce::CharacterFunctions::toUpperCase(c));
        if (typed_.size() < 2) { repaint(); return; }
        const std::string code = typed_.substr(0, 2);
        clearTyped();
        setFxCommand(t, f, row, code.c_str());
        cur_.field = f + 1;  // on to the value
        repaint();
        describeCursor();
        return;
    }
    if (!juce::CharacterFunctions::isDigit(c)) return;
    typed_ += char(c);
    const int value = juce::jmin(fieldMax(f), std::stoi(typed_));
    const bool full = int(typed_.size()) >= fieldLen(f);
    editSteps([&](mt::Pattern& p) { setNum(p.at(t, row), f, f == Ins ? (value >= 1 ? value : -1) : value); }, f == Ins);
    if (full) {
        clearTyped();
        moveCursor(stepJump, 0, false);
    } else {
        repaint();
    }
}

void PatternGrid::setFxCommand(int t, int f, int row, const char* code) {
    const int fi = fxIdx(f);
    editSteps([&](mt::Pattern& p) {
        if (t >= int(p.tracks.size()) || row >= p.length) return;
        auto& s = p.at(t, row);
        char* dst = s.fxCode(fi);
        auto& v = s.fxVal(fi);
        if (!code || !code[0]) { dst[0] = dst[1] = 0; v = -1; return; }
        dst[0] = code[0]; dst[1] = code[1]; dst[2] = 0;
        if (v < 0) v = 0;
    });
}

void PatternGrid::clearField(bool wholeStep) {
    if (!hasSel_) {
        const int t = cur_.track, r = cur_.row, f = cur_.field;
        editSteps([&](mt::Pattern& p) {
            if (t >= int(p.tracks.size()) || r >= p.length) return;
            auto& s = p.at(t, r);
            if (wholeStep) { s = mt::Step{}; return; }
            clearOne(s, f);
            if (isFx(f)) { clearOne(s, cmdOf(f)); clearOne(s, cmdOf(f) + 1); }
        }, true);
        moveCursor(stepJump, 0, false);
        return;
    }
    editSteps([&](mt::Pattern& p) {
        forEachSelected([&](int t, int f, int r) {
            if (t >= int(p.tracks.size()) || r >= p.length) return;
            if (wholeStep) p.at(t, r) = mt::Step{};
            else clearOne(p.at(t, r), f);
        });
    }, true);
    status("Cleared");
}

void PatternGrid::copySel(bool cut) {
    clip_.clear();
    if (!hasSel_) {  // no selection: the cursor's whole step
        ClipTrack c;
        c.fields = fieldsOf(cur_.track);
        if (const auto* s = pat_.get(cur_.track, cur_.row)) c.steps.push_back(*s);
        clip_.push_back(c);
    } else {
        const auto s = selection();
        for (int t = s.t0; t <= s.t1; ++t) {
            ClipTrack c;
            const auto fs = fieldsOf(t);
            for (int i = 0; i < int(fs.size()); ++i)
                if (!((t == s.t0 && i < s.i0) || (t == s.t1 && i > s.i1))) c.fields.push_back(fs[size_t(i)]);
            for (int r = s.r0; r <= s.r1; ++r)
                if (const auto* st = pat_.get(t, r)) c.steps.push_back(*st);
            clip_.push_back(c);
        }
    }
    const int rows = clip_.empty() ? 0 : int(clip_[0].steps.size());
    juce::String what;
    if (clip_.size() == 1 && clip_[0].fields.size() == 1) what = laneName(clip_[0].fields[0]) + " lane";
    else if (clip_.size() == 1) what = "track " + juce::String((hasSel_ ? selection().t0 : cur_.track) + 1);
    else what = juce::String(clip_.size()) + " tracks";
    status(juce::String(cut ? "Cut " : "Copied ") + juce::String(rows) + " steps of " + what);
    if (cut && hasSel_) {
        editSteps([&](mt::Pattern& p) {
            forEachSelected([&](int t, int f, int r) {
                if (t < int(p.tracks.size()) && r < p.length) clearOne(p.at(t, r), f);
            });
        }, true);
    } else if (cut) {
        const int t = cur_.track, r = cur_.row;
        editSteps([&](mt::Pattern& p) { if (t < int(p.tracks.size()) && r < p.length) p.at(t, r) = mt::Step{}; }, true);
    }
}

void PatternGrid::paste() {
    if (clip_.empty()) { status("Nothing copied yet"); return; }
    const int t0 = hasSel_ ? selection().t0 : cur_.track;
    const int r0 = hasSel_ ? selection().r0 : cur_.row;
    // one lane copied: it goes into the cursor's lane when that holds the same kind of value (A1 → A3, FX1 → FX2, VOL → A2)
    const bool oneLane = clip_.size() == 1 && clip_[0].fields.size() == 1;
    const int curField = hasSel_ ? fieldsOf(t0)[size_t(selection().i0)] : cur_.field;
    const int dstLane = oneLane && fieldKind(curField) == fieldKind(clip_[0].fields[0]) ? curField : -1;
    int missing = 0;
    editSteps([&](mt::Pattern& p) {
        for (size_t i = 0; i < clip_.size(); ++i) {
            const int tt = t0 + int(i);
            if (tt >= int(p.tracks.size())) break;
            for (int fs : clip_[i].fields) {
                const int fd = dstLane >= 0 ? dstLane : fs;
                if (!hasField(tt, fd) && !isFx(fd)) { ++missing; continue; }
                for (size_t r = 0; r < clip_[i].steps.size(); ++r) {
                    const int rr = r0 + int(r);
                    if (rr >= p.length) break;
                    copyOne(p.at(tt, rr), clip_[i].steps[r], fd, fs);
                }
            }
        }
    }, true);
    status(missing ? "Pasted (lanes this track doesn't have were left out)" : "Pasted");
}

void PatternGrid::interpolate() {
    if (!hasSel_) { status("Select rows in a lane first (click a lane name, or Shift+arrows), then Cmd+I"); return; }
    const auto s = selection();
    if (s.r1 - s.r0 < 2) { status("Select at least 3 rows to interpolate"); return; }
    editSteps([&](mt::Pattern& p) {
        for (int t = s.t0; t <= s.t1 && t < int(p.tracks.size()); ++t) {
            const auto fs = fieldsOf(t);
            for (int i = 0; i < int(fs.size()); ++i) {
                if ((t == s.t0 && i < s.i0) || (t == s.t1 && i > s.i1)) continue;
                const int f = fs[size_t(i)];
                if (fieldKind(f) != 3) continue;
                int ra = -1, rb = -1;
                for (int r = s.r0; r <= s.r1 && r < p.length; ++r)
                    if (getNum(p.at(t, r), f) >= 0) { if (ra < 0) ra = r; rb = r; }
                if (ra < 0 || rb <= ra) continue;
                const int va = getNum(p.at(t, ra), f), vb = getNum(p.at(t, rb), f);
                for (int r = ra; r <= rb; ++r)
                    setNum(p.at(t, r), f, juce::roundToInt(va + double(vb - va) * double(r - ra) / double(rb - ra)));
            }
        }
    });
    status("Interpolated");
}

void PatternGrid::transpose(int semis) {
    std::vector<std::pair<int, int>> cells;
    if (!hasSel_) cells.emplace_back(cur_.track, cur_.row);
    else forEachSelected([&](int t, int f, int r) { if (f == Note) cells.emplace_back(t, r); });
    if (hasSel_ && cells.empty()) { status("Transpose works on the NOTE lane: include it in the selection"); return; }
    editSteps([&](mt::Pattern& p) {
        for (auto [t, r] : cells)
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

// ---- automation lanes and track settings -------------------------------------------------------------------------------
namespace {
double patchNorm(const mt::Sound& snd, const std::string& id) {
    const auto* spec = syn::engine(snd.engine);
    if (!spec) return 0.5;
    const int i = spec->index(id);
    if (i < 0) return 0.5;
    const auto patch = mt::patchOf(*spec, snd);
    return syn::toNorm(spec->params[size_t(i)], patch[size_t(i)]);
}
}  // namespace

void PatternGrid::addLane(int t, const std::string& paramId) {
    const int lane = proc_.addAutoLane(t, paramId);
    if (lane < 0) { status("A track has at most 32 automation lanes"); return; }
    refresh();
    status("Lane A" + juce::String(lane + 1) + " drives " + tracks_[size_t(t)].lanes[size_t(lane)].label + " (Reaper: T" +
           juce::String(t + 1).paddedLeft('0', 2) + " A" + juce::String(lane + 1) + ")");
}

void PatternGrid::setLaneParam(int t, int lane, const std::string& paramId) {
    bool taken = false;
    double norm = 0.5;
    proc_.edit([&](mt::Song& s) {
        if (t >= s.trackCount()) return;
        auto& ap = s.tracks[size_t(t)].autoParams;
        if (lane >= int(ap.size())) return;
        for (size_t k = 0; k < ap.size(); ++k)
            if (int(k) != lane && ap[k] == paramId) taken = true;
        if (taken) return;
        ap[size_t(lane)] = paramId;
        norm = patchNorm(s.trackSound(t), paramId);
    });
    if (taken) { status("Another lane already drives that parameter"); return; }
    proc_.syncAutoParam(t, lane, norm);
    refresh();
}

void PatternGrid::removeLane(int t, int lane) {
    proc_.edit([&](mt::Song& s) { s.removeAutoLane(t, lane); });
    undo_.clear();  // the lanes moved: older snapshots don't line up any more
    redo_.clear();
    hasSel_ = false;
    refresh();
    status("Lane A" + juce::String(lane + 1) + " removed");
}

void PatternGrid::copyTrackSettings(int t) {
    proc_.read([&](const mt::Song& s) { if (t < s.trackCount()) trackClip_ = s.tracks[size_t(t)]; });
    status("Copied track " + juce::String(t + 1) + "'s sound and settings");
}

void PatternGrid::pasteTrackSettings(int t) {
    if (!trackClip_) return;
    const mt::Track src = *trackClip_;
    proc_.edit([&](mt::Song& s) {
        if (t >= s.trackCount()) return;
        auto& d = s.tracks[size_t(t)];
        // the sound, what it plays and how; the name, colour, MIDI channel, mute and solo stay
        d.own = src.own;
        d.defaultInst = src.defaultInst;
        d.volume = src.volume;
        d.pan = src.pan;
        d.hold = src.hold;
        d.ownOutput = src.ownOutput;
        d.autoParams = src.autoParams;
        d.ext = src.ext;
    }, true);
    if (onTrackChanged) onTrackChanged();
    refresh();
    status("Pasted sound and settings onto track " + juce::String(t + 1));
}

void PatternGrid::addParamItems(juce::PopupMenu& m, int t, const std::function<void(const std::string&)>& pick, const std::string& current) {
    if (t < 0 || t >= int(tracks_.size())) return;
    std::vector<std::string> bound;
    for (const auto& l : tracks_[size_t(t)].lanes) bound.push_back(l.id);
    if (tracks_[size_t(t)].ext) {
        const auto& names = tracks_[size_t(t)].extNames;
        if (names.empty()) { m.addItem("(add the instrument's parameters in the side panel)", false, false, nullptr); return; }
        for (int i = 0; i < int(names.size()); ++i) {
            const std::string id = mt::extParamId(i);
            const bool isBound = std::find(bound.begin(), bound.end(), id) != bound.end();
            const bool isCurrent = id == current;
            m.addItem(names[size_t(i)].empty() ? "EXT " + juce::String(i + 1) : util::utf8(names[size_t(i)]).toUpperCase(), !isBound || isCurrent,
                      isBound || isCurrent, [pick, id] { pick(id); });
        }
        return;
    }
    const auto* spec = syn::engine(tracks_[size_t(t)].engine);
    if (!spec) { m.addItem("(this track's sound has no parameters)", false, false, nullptr); return; }
    std::vector<bool> placed(spec->params.size(), false);
    auto item = [&](juce::PopupMenu& sub, int i) {
        const auto& p = spec->params[size_t(i)];
        if (p.kind != 'k') return;  // knobs only: a ramp across a switch means nothing
        const bool isBound = std::find(bound.begin(), bound.end(), p.id) != bound.end();
        const bool isCurrent = p.id == current;
        juce::Component::SafePointer<PatternGrid> sp(this);
        const std::string id = p.id;
        sub.addItem(util::utf8(p.label).toUpperCase(), !isBound || isCurrent, isBound || isCurrent, [sp, pick, id] { if (sp) pick(id); });
    };
    for (const auto& g : spec->groups) {
        juce::PopupMenu sub;
        for (int i : g.params)
            if (i >= 0 && i < int(spec->params.size()) && !placed[size_t(i)]) { placed[size_t(i)] = true; item(sub, i); }
        if (sub.getNumItems() > 0) m.addSubMenu(util::utf8(g.label).toUpperCase(), sub);
    }
    juce::PopupMenu rest;
    for (int i = 0; i < int(spec->params.size()); ++i)
        if (!placed[size_t(i)]) item(rest, i);
    if (rest.getNumItems() > 0) m.addSubMenu("MORE", rest);
}

// ---- lane tools (the web app's lane-header menus) ------------------------------------------------------------------
void PatternGrid::laneTool(int t, const juce::String& what, const std::function<void(mt::Pattern&)>& fn) {
    editSteps([&](mt::Pattern& p) { if (t >= 0 && t < int(p.tracks.size())) fn(p); }, true);
    status("Track " + juce::String(t + 1) + ": " + what);
}

void PatternGrid::addNoteTools(juce::PopupMenu& m, int t) {
    juce::Component::SafePointer<PatternGrid> sp(this);
    auto tool = [sp, t](const juce::String& what, std::function<void(mt::Pattern&)> fn) {
        return [sp, t, what, fn] { if (sp) sp->laneTool(t, what, fn); };
    };
    namespace L = mt::lanes;
    m.addSectionHeader("TRANSPOSE (WHOLE TRACK)");
    for (int semis : {-24, -12, -1, 1, 12, 24})
        m.addItem((semis > 0 ? "+" : "") + juce::String(semis) + (std::abs(semis) == 1 ? " semitone" : " semitones"),
                  tool("transposed " + juce::String(semis), [t, semis](mt::Pattern& p) { L::transpose(p, t, semis); }));
    m.addSectionHeader("SHAPE THIS TRACK'S NOTES");
    m.addItem("Shift notes one row earlier", tool("notes shifted earlier", [t](mt::Pattern& p) { L::shiftNotes(p, t, -1); }));
    m.addItem("Shift notes one row later", tool("notes shifted later", [t](mt::Pattern& p) { L::shiftNotes(p, t, 1); }));
    m.addItem("Reverse (back to front)", tool("notes reversed", [t](mt::Pattern& p) { L::reverseNotes(p, t); }));
    m.addItem("Invert (mirror the melody)", tool("notes inverted", [t](mt::Pattern& p) { L::invertNotes(p, t); }));
    m.addItem("Double (repeat onto the next row)", tool("notes doubled", [t](mt::Pattern& p) { L::doubleNotes(p, t); }));
    m.addItem("Add note-offs after notes", tool("note-offs added", [t](mt::Pattern& p) { L::addNoteOffs(p, t); }));
    m.addItem("Remove note-offs", tool("note-offs removed", [t](mt::Pattern& p) { L::clearNoteOffs(p, t); }));
    juce::PopupMenu fold;
    for (int o = 1; o <= 6; ++o)
        fold.addItem("C" + juce::String(o) + " to B" + juce::String(o), tool("folded into octave " + juce::String(o), [t, o](mt::Pattern& p) {
            L::octaveFold(p, t, (o + 1) * 12, (o + 1) * 12 + 11);
        }));
    m.addSubMenu("Fold into one octave", fold);
    juce::PopupMenu snap;
    static const char* roots[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    for (int r = 0; r < 12; ++r) {
        juce::PopupMenu sc;
        for (const auto& scl : L::scales()) {
            const auto mask = scl.mask;
            sc.addItem(scl.name, tool(juce::String("snapped to ") + roots[r] + " " + scl.name, [t, r, mask](mt::Pattern& p) { L::snap(p, t, r, mask); }));
        }
        snap.addSubMenu(roots[r], sc);
    }
    m.addSubMenu("Snap to scale", snap);
    m.addSectionHeader("VELOCITY (VOL OF EVERY NOTE)");
    juce::PopupMenu vel;
    for (int v : {40, 64, 80, 96, 110, 127}) vel.addItem("All " + juce::String(v), tool("velocity " + juce::String(v), [t, v](mt::Pattern& p) { L::velocity(p, t, v); }));
    vel.addItem("Random 55-110", tool("random velocity", [t](mt::Pattern& p) { L::randomVelocity(p, t, 55, 110, uint32_t(juce::Random::getSystemRandom().nextInt())); }));
    vel.addItem("Humanize (+/- 12)", tool("humanized", [t](mt::Pattern& p) { L::humanize(p, t, 12, uint32_t(juce::Random::getSystemRandom().nextInt())); }));
    m.addSubMenu("Velocity", vel);
}

void PatternGrid::addLaneTools(juce::PopupMenu& m, int t, int f) {
    namespace L = mt::lanes;
    juce::Component::SafePointer<PatternGrid> sp(this);
    const int lane = toolLane(isFxCmd(f) ? f + 1 : f);
    const juce::String nm = isAuto(f) ? tracks_[size_t(t)].lanes[size_t(f - Au0)].label : laneName(f);
    auto tool = [sp, t, nm](const juce::String& what, std::function<void(mt::Pattern&)> fn) {
        return [sp, t, nm, what, fn] { if (sp) sp->laneTool(t, nm + " " + what, fn); };
    };
    if (!L::isValue(lane)) return;
    const int mx = L::laneMax(lane);
    m.addSectionHeader("QUICK TOOLS");
    m.addItem("Ramp 0 > " + juce::String(mx), tool("ramp up", [t, lane, mx](mt::Pattern& p) { L::ramp(p, t, lane, 0, mx, L::Curve::Linear); }));
    m.addItem("Scale depth 50%", tool("x0.5", [t, lane](mt::Pattern& p) { L::scale(p, t, lane, 0.5, 0); }));
    m.addItem("Flip (invert values)", tool("flipped", [t, lane](mt::Pattern& p) { L::flip(p, t, lane); }));
    juce::PopupMenu ramp;
    for (int c = 0; c < int(L::Curve::Count); ++c) {
        const auto cv = L::Curve(c);
        ramp.addItem(juce::String(L::curveName(cv)) + "  0 > " + juce::String(mx), tool(juce::String(L::curveName(cv)).toLowerCase() + " ramp up",
                     [t, lane, mx, cv](mt::Pattern& p) { L::ramp(p, t, lane, 0, mx, cv); }));
        ramp.addItem(juce::String(L::curveName(cv)) + "  " + juce::String(mx) + " > 0", tool(juce::String(L::curveName(cv)).toLowerCase() + " ramp down",
                     [t, lane, mx, cv](mt::Pattern& p) { L::ramp(p, t, lane, mx, 0, cv); }));
    }
    if (hasSel_) {
        const auto sel = selection();
        if (sel.t0 == t && sel.t1 == t) {
            ramp.addSeparator();
            const int r0 = sel.r0, r1 = sel.r1;
            ramp.addItem("Selected rows only: 0 > " + juce::String(mx), tool("ramp over the selection", [t, lane, mx, r0, r1](mt::Pattern& p) {
                L::ramp(p, t, lane, 0, mx, L::Curve::Linear, r0, r1);
            }));
        }
    }
    m.addSubMenu("Ramp whole lane", ramp);
    juce::PopupMenu depth;
    depth.addItem("Half (x0.5)", tool("x0.5", [t, lane](mt::Pattern& p) { L::scale(p, t, lane, 0.5, 0); }));
    depth.addItem("Deeper (x1.5)", tool("x1.5", [t, lane](mt::Pattern& p) { L::scale(p, t, lane, 1.5, 0); }));
    depth.addItem("+10", tool("+10", [t, lane](mt::Pattern& p) { L::scale(p, t, lane, 1, 10); }));
    depth.addItem("-10", tool("-10", [t, lane](mt::Pattern& p) { L::scale(p, t, lane, 1, -10); }));
    m.addSubMenu("Depth / offset (filled steps)", depth);
    juce::PopupMenu fill;
    for (int v : {0, 32, 64, 96, mx}) fill.addItem("All " + juce::String(v), tool("= " + juce::String(v), [t, lane, v](mt::Pattern& p) { L::constant(p, t, lane, v); }));
    fill.addSeparator();
    for (int n : {2, 4, 8, 16})
        fill.addItem("Every " + juce::String(n) + " steps: " + juce::String(mx), tool("every " + juce::String(n), [t, lane, n, mx](mt::Pattern& p) { L::every(p, t, lane, n, 0, mx); }));
    fill.addItem("Off-beats (every 4, from step 2): " + juce::String(mx), tool("off-beats", [t, lane, mx](mt::Pattern& p) { L::every(p, t, lane, 4, 2, mx); }));
    fill.addSeparator();
    fill.addItem("Random, every step", tool("randomized", [t, lane, mx](mt::Pattern& p) { L::randomize(p, t, lane, 0, mx, uint32_t(juce::Random::getSystemRandom().nextInt()), 1); }));
    fill.addItem("Random, every 4 steps", tool("randomized", [t, lane, mx](mt::Pattern& p) { L::randomize(p, t, lane, 0, mx, uint32_t(juce::Random::getSystemRandom().nextInt()), 4); }));
    fill.addItem("Random, gentle (40-88)", tool("randomized", [t, lane](mt::Pattern& p) { L::randomize(p, t, lane, 40, 88, uint32_t(juce::Random::getSystemRandom().nextInt()), 1); }));
    m.addSubMenu("Fill", fill);
    juce::PopupMenu move;
    move.addItem("Rotate one step earlier", tool("rotated", [t, lane](mt::Pattern& p) { L::rotate(p, t, lane, -1); }));
    move.addItem("Rotate one step later", tool("rotated", [t, lane](mt::Pattern& p) { L::rotate(p, t, lane, 1); }));
    move.addItem("Reverse in time", tool("reversed", [t, lane](mt::Pattern& p) { L::reverseLane(p, t, lane); }));
    m.addSubMenu("Move", move);
}

void PatternGrid::addCurveTools(juce::PopupMenu& m, int t, int k) {
    juce::Component::SafePointer<PatternGrid> sp(this);
    const bool has = pat_.curve(t, k) != nullptr;
    const int len = pat_.length;
    auto curveEdit = [sp, t, k](const juce::String& what, std::function<void(mt::Envelope&, int len)> fn) {
        return [sp, t, k, what, fn] {
            if (!sp) return;
            sp->laneTool(t, "A" + juce::String(k + 1) + " " + what, [t, k, fn](mt::Pattern& p) {
                if (t >= int(p.curves.size())) return;
                auto& e = p.curves[size_t(t)][size_t(k)];
                fn(e, p.length);
                e.clamp(float(p.length));
            });
        };
    };
    m.addItem("Draw a curve (AUTOMATION box)", [sp, t, k] { if (sp && sp->onShowCurve) sp->onShowCurve(t, k); });
    juce::PopupMenu shapes;
    for (int i = 0; i < int(mt::Shape::Count); ++i) {
        const auto sh = mt::Shape(i);
        shapes.addItem(juce::String(mt::shapeName(sh)) + "  -  " + mt::shapeHint(sh), curveEdit(juce::String("curve: ") + mt::shapeName(sh), [sh](mt::Envelope& e, int L) {
            mt::ShapeOptions o;
            o.x0 = 0;
            o.x1 = L;
            o.cycles = (sh == mt::Shape::Euclid || sh == mt::Shape::StairsUp || sh == mt::Shape::StairsDown || sh == mt::Shape::Bounce) ? 4 : 1;
            o.seed = uint32_t((juce::Random::getSystemRandom().nextInt()));
            e.replace(0, L, mt::makeShape(sh, o));
        }));
    }
    m.addSubMenu("Curve shape over the pattern", shapes);
    juce::PopupMenu lfo;
    for (int cyc : {1, 2, 4, 8, 16})
        for (auto sh : {mt::Shape::Sine, mt::Shape::Triangle, mt::Shape::SawUp, mt::Shape::Square})
            lfo.addItem(juce::String(mt::shapeName(sh)) + " x" + juce::String(cyc), curveEdit(juce::String(mt::shapeName(sh)) + " LFO", [sh, cyc](mt::Envelope& e, int L) {
                mt::ShapeOptions o;
                o.x0 = 0; o.x1 = L; o.cycles = cyc;
                e.replace(0, L, mt::makeShape(sh, o));
            }));
    m.addSubMenu("LFO (cycles per pattern)", lfo);
    juce::PopupMenu ops;
    ops.addItem("Invert", has, false, curveEdit("curve inverted", [](mt::Envelope& e, int L) { mt::invert(e, 0, L); }));
    ops.addItem("Reverse", has, false, curveEdit("curve reversed", [](mt::Envelope& e, int L) { mt::reverse(e, 0, L); }));
    ops.addItem("Smooth", has, false, curveEdit("curve smoothed", [](mt::Envelope& e, int L) { mt::smooth(e, 0, L, 0.5f); }));
    ops.addItem("Quantize to steps", has, false, curveEdit("curve quantized", [](mt::Envelope& e, int L) { mt::quantizeX(e, 0, L, 1.0); }));
    ops.addItem("Randomize a little", has, false, curveEdit("curve randomized", [](mt::Envelope& e, int L) { mt::randomize(e, 0, L, 0.15f, uint32_t((juce::Random::getSystemRandom().nextInt()))); }));
    ops.addItem("Double speed", has, false, curveEdit("curve x2", [](mt::Envelope& e, int L) { mt::stretch(e, 0, L, 0.5); mt::repeatRange(e, 0, L / 2.0, L); }));
    ops.addItem("Shift one step later", has, false, curveEdit("curve shifted", [](mt::Envelope& e, int L) { mt::shiftTime(e, 1, L); }));
    ops.addItem("Squash into the middle (25-75%)", has, false, curveEdit("curve squashed", [](mt::Envelope& e, int L) { mt::scaleRange(e, 0, L, 0.25f, 0.75f); }));
    m.addSubMenu("Reshape the curve", ops, has);
    m.addItem("Bake the curve into the steps", has, false, [sp, t, k] {
        if (!sp) return;
        sp->laneTool(t, "A" + juce::String(k + 1) + " curve baked into steps", [t, k](mt::Pattern& p) {
            if (t >= int(p.curves.size())) return;
            const auto v = mt::bakeToSteps(p.curves[size_t(t)][size_t(k)], p.length);
            for (int i = 0; i < p.length && i < int(v.size()); ++i) p.at(t, i).au[size_t(k)] = int16_t(v[size_t(i)]);
            p.curves[size_t(t)][size_t(k)] = mt::Envelope{};
        });
    });
    m.addItem("A curve from the steps", !has, false, curveEdit("curve from the steps", [t, k, sp](mt::Envelope& e, int L) {
        std::vector<int> v(size_t(L), -1);
        if (sp)
            for (int i = 0; i < L; ++i)
                if (const auto* st = sp->pat_.get(t, i)) v[size_t(i)] = st->au[size_t(k)];
        e = mt::fromSteps(v);
    }));
    m.addItem("Clear the curve", has, false, curveEdit("curve cleared", [](mt::Envelope& e, int) { e = mt::Envelope{}; }));
    juce::ignoreUnused(len);
}

void PatternGrid::addControllerItems(juce::PopupMenu& m, int t, const std::string& paramId, const juce::String& label) {
    juce::Component::SafePointer<PatternGrid> sp(this);
    mt::ControllerMap map;
    proc_.read([&](const mt::Song& s) { map = s.controller; });
    m.addSectionHeader("MAX49 / CONTROLLER > " + label);
    m.addItem("Learn: move a fader, knob, button or pad now", [sp, t, paramId] {
        if (!sp) return;
        sp->proc_.learnFor(t, paramId);
        sp->status("Move a control on the " + juce::String(juce::CharPointer_UTF8(sp->proc_.controllerName().c_str())) + " for this lane (Esc in the CONTROLLER matrix cancels)");
    });
    juce::PopupMenu pick;
    juce::PopupMenu sub[mt::CtlControl::KindCount];
    for (int i = 0; i < int(map.controls.size()); ++i) {
        const auto& c = map.controls[size_t(i)];
        bool on = false;
        for (const auto& tg : c.targets) on = on || (tg.track == t && tg.param == paramId);
        juce::String txt = util::utf8(c.name);
        if (c.msg == mt::CtlControl::CC) txt << "  (CC " << c.number << ")";
        else if (c.msg == mt::CtlControl::Note) txt << "  (" << util::utf8(mt::noteName(c.number)) << ")";
        else txt << "  (not learned)";
        if (!c.targets.empty() && !on) txt << "  +" << int(c.targets.size());
        auto& dst = sub[size_t(juce::jlimit(0, int(mt::CtlControl::KindCount) - 1, int(c.kind)))];
        dst.addItem(txt, true, on, [sp, i, t, paramId, on] {
            if (!sp) return;
            sp->proc_.edit([&](mt::Song& s) {
                if (i >= int(s.controller.controls.size())) return;
                auto& tg = s.controller.controls[size_t(i)].targets;
                if (on) tg.erase(std::remove_if(tg.begin(), tg.end(), [&](const mt::CtlTarget& x) { return x.track == t && x.param == paramId; }), tg.end());
                else tg.push_back({t, paramId, 0.f, 1.f});
            });
            sp->status(on ? "Control unmapped from this lane" : "Mapped: that control now moves this lane (and anything else it drives)");
        });
    }
    for (int k = 0; k < mt::CtlControl::KindCount; ++k)
        if (sub[k].getNumItems() > 0) m.addSubMenu(juce::String(mt::ctlKindName(mt::CtlControl::Kind(k))) + "S", sub[k]);
    m.addItem("Open the CONTROLLER matrix...", [sp] { if (sp && sp->onShowController) sp->onShowController(); });
}

bool PatternGrid::addPluginParamItems(juce::PopupMenu& m, int t, const std::function<void(int, int, const std::string&)>& pick) {
    if (t < 0 || t >= int(tracks_.size())) return false;
    const auto& reach = tracks_[size_t(t)].reach;
    if (reach.empty()) {
        m.addItem("(no plug-in list yet: run \"MAX Tracker - Bridge service\" in Reaper, or open the Control Hub)", false, false, nullptr);
        return false;
    }
    for (int fi = 0; fi < int(reach.size()); ++fi) {
        const auto& fx = reach[size_t(fi)];
        juce::PopupMenu pm;
        const int n = int(fx.params.size());
        auto add = [&](juce::PopupMenu& dst, int i) {
            const auto& [idx, name] = fx.params[size_t(i)];
            const std::string nm = name;
            const int pidx = idx;
            dst.addItem(util::utf8(name), [pick, fi, pidx, nm] { pick(fi, pidx, nm); });
        };
        if (n <= 48) {
            for (int i = 0; i < n; ++i) add(pm, i);
        } else {  // big plug-ins: 40 parameters per sub-menu, named by their first and last
            for (int a = 0; a < n; a += 40) {
                juce::PopupMenu chunk;
                const int b = juce::jmin(n, a + 40);
                for (int i = a; i < b; ++i) add(chunk, i);
                pm.addSubMenu(util::utf8(fx.params[size_t(a)].second).substring(0, 14) + " ... " + util::utf8(fx.params[size_t(b - 1)].second).substring(0, 14), chunk);
            }
        }
        juce::String title = util::utf8(fx.name);
        if (!fx.where.empty()) title << "  (" << util::utf8(fx.where) << ")";
        m.addSubMenu(title + "  [" + juce::String(n) + "]", pm);
    }
    return true;
}

void PatternGrid::pickPluginParam(int t, int plugin, int fxParam, const std::string& name, int lane) {
    int ext = -1, got = -1, cc = -1;
    bool taken = false;
    proc_.edit([&](mt::Song& s) {
        if (t >= s.trackCount()) return;
        auto& tr = s.tracks[size_t(t)];
        if (plugin < 0 || plugin >= int(tr.ext.reach.size())) return;
        const auto fx = tr.ext.reach[size_t(plugin)];
        ext = tr.ext.paramFor(fx, fxParam, name);
        if (ext < 0) return;
        cc = tr.ext.params[size_t(ext)].number;
        const auto id = mt::extParamId(ext);
        if (lane >= 0 && lane < int(tr.autoParams.size())) {
            for (size_t k = 0; k < tr.autoParams.size(); ++k)
                if (int(k) != lane && tr.autoParams[k] == id) taken = true;
            if (!taken) { tr.autoParams[size_t(lane)] = id; got = lane; }
        } else {
            got = s.addAutoLane(t, id);
        }
    }, true);
    if (ext < 0) { status("No free CC left on this track for another plug-in parameter"); return; }
    if (taken) { status("Another lane already drives that parameter"); return; }
    if (got < 0) { status("A track has at most 32 automation lanes"); return; }
    proc_.syncAutoParam(t, got, 0.5);
    if (onTrackChanged) onTrackChanged();
    refresh();
    status("A" + juce::String(got + 1) + " drives " + util::utf8(name) + " (CC " + juce::String(cc) + " on channel " +
           juce::String(tracks_[size_t(t)].midiChannel) + "; the Reaper bridge service links it)");
}

void PatternGrid::showHeaderMenu(int t, int f) {
    if (t < 0 || t >= int(tracks_.size())) return;
    juce::Component::SafePointer<PatternGrid> sp(this);
    auto act = [sp](std::function<void(PatternGrid&)> fn) { return [sp, fn] { if (sp) fn(*sp); }; };
    const auto& info = tracks_[size_t(t)];
    const bool canAdd = laneCount(t) < mt::kAutoLanes && (!info.engine.empty() || info.ext);
    juce::PopupMenu m;
    if (f < 0) {
        m.addSectionHeader("TRACK " + juce::String(t + 1) + "  " + info.name);
        m.addItem("Copy track (this pattern)", act([t](PatternGrid& g) { g.selectTrack(t, false); g.copySel(false); }));
        m.addItem("Cut track", act([t](PatternGrid& g) { g.selectTrack(t, false); g.copySel(true); }));
        m.addItem("Paste here", !clip_.empty(), false, act([t](PatternGrid& g) { g.hasSel_ = false; g.cur_ = {t, Note, 0}; g.paste(); }));
        m.addItem("Clear track", act([t](PatternGrid& g) { g.selectTrack(t, false); g.clearField(false); }));
        m.addSeparator();
        m.addItem("Copy sound + settings", act([t](PatternGrid& g) { g.copyTrackSettings(t); }));
        m.addItem("Paste sound + settings", trackClip_.has_value(), false, act([t](PatternGrid& g) { g.pasteTrackSettings(t); }));
        m.addSeparator();
        juce::PopupMenu add;
        addParamItems(add, t, [sp, t](const std::string& id) { if (sp) sp->addLane(t, id); });
        m.addSubMenu(info.ext ? "Add automation lane (linked parameters)" : "Add automation lane", add, canAdd);
        juce::PopupMenu plug;
        addPluginParamItems(plug, t, [sp, t](int fi, int pi, const std::string& nm) { if (sp) sp->pickPluginParam(t, fi, pi, nm, -1); });
        m.addSubMenu("Add a lane for a plug-in parameter", plug, laneCount(t) < mt::kAutoLanes);
        if (info.ext && !info.extNames.empty())
            m.addItem("Lanes for every linked parameter", canAdd, false, act([t](PatternGrid& g) {
                int n = 0;
                for (int i = 0; i < int(g.tracks_[size_t(t)].extNames.size()); ++i) if (g.proc_.addAutoLane(t, mt::extParamId(i)) >= 0) ++n;
                g.refresh();
                g.status(juce::String(n) + " lanes");
            }));
        m.addItem("Read the plug-ins' parameters from Reaper", act([](PatternGrid& g) {
            g.proc_.requestCatalog();
            g.status("Asked Reaper for the plug-ins' parameters (the bridge service or the Control Hub answers in a moment)");
        }));
        if (laneCount(t) > 0) {
            juce::PopupMenu rem;
            for (int k = 0; k < laneCount(t); ++k)
                rem.addItem("A" + juce::String(k + 1) + "  " + info.lanes[size_t(k)].label, act([t, k](PatternGrid& g) { g.removeLane(t, k); }));
            m.addSubMenu("Remove automation lane", rem);
        }
        m.addSeparator();
        juce::PopupMenu notes;
        addNoteTools(notes, t);
        m.addSubMenu("Note tools", notes);
        m.addItem("CONTROLLER matrix (MAX49)...", act([](PatternGrid& g) { if (g.onShowController) g.onShowController(); }));
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition());
        return;
    }

    const int lf = cmdOf(f);
    juce::String name = laneName(lf);
    if (isAuto(lf)) name << "  " << info.lanes[size_t(lf - Au0)].label;
    m.addSectionHeader("TRK " + juce::String(t + 1).paddedLeft('0', 2) + " - " + name + "    AT STEP " + juce::String(cur_.row).paddedLeft('0', 2));
    const auto sel = [lf, t](PatternGrid& g) {
        g.selectLane(t, lf, false);
        if (isFxCmd(lf)) g.cur_.field = lf + 1;  // the command and its value go together
    };

    if (lf == Note) {
        addNoteTools(m, t);
    } else {
        addLaneTools(m, t, lf);
    }

    if (isAuto(lf)) {
        const int k = lf - Au0;
        m.addSectionHeader("AUTOMATION LANE A" + juce::String(k + 1));
        juce::PopupMenu curve;
        addCurveTools(curve, t, k);
        m.addSubMenu(pat_.curve(t, k) ? "Curve (this lane has one)" : "Curve", curve);
        juce::PopupMenu change;
        addParamItems(change, t, [sp, t, k](const std::string& id) { if (sp) sp->setLaneParam(t, k, id); }, info.lanes[size_t(k)].id);
        m.addSubMenu(info.ext ? "Drive another linked parameter" : "Drive another parameter", change);
        juce::PopupMenu plug;
        addPluginParamItems(plug, t, [sp, t, k](int fi, int pi, const std::string& nm) { if (sp) sp->pickPluginParam(t, fi, pi, nm, k); });
        m.addSubMenu("Drive a plug-in parameter (from Reaper)", plug);
        m.addItem("Remove lane A" + juce::String(k + 1), act([t, k](PatternGrid& g) { g.removeLane(t, k); }));
        if (!info.lanes[size_t(k)].id.empty()) {
            juce::PopupMenu ctl;
            addControllerItems(ctl, t, info.lanes[size_t(k)].id, info.lanes[size_t(k)].label);
            m.addSubMenu("MAX49 / controller", ctl);
        }
    }
    if (isFxCmd(lf)) {
        const int fi = fxIdx(lf);
        m.addSectionHeader(laneName(lf) + " COMMANDS");
        juce::PopupMenu every;
        for (const auto& c : fxinfo::commands())
            if (c.plays) {
                const std::string code = c.code;
                every.addItem(juce::String(c.code) + "  " + c.label + "  -  " + c.hint, [sp, t, fi, code] {
                    if (sp) sp->laneTool(t, "FX" + juce::String(fi + 1) + " = " + juce::String(code) + " on every step", [t, fi, code](mt::Pattern& p) {
                        mt::lanes::fxCommand(p, t, fi, code.c_str());
                    });
                });
            }
        m.addSubMenu("Command on every step", every);
        juce::PopupMenu help;
        for (const auto& c : fxinfo::commands())
            if (c.plays) help.addItem(juce::String(c.code) + "  " + c.label + "  -  " + c.hint, false, false, nullptr);
        m.addSubMenu("What the commands do (right-click a cell to set one)", help);
        // the plug-in's real parameters: each one becomes an automation lane (the FX lanes hold commands, not knobs)
        m.addSectionHeader("THE PLUG-IN'S PARAMETERS > NEW LANE");
        juce::PopupMenu plug;
        if (addPluginParamItems(plug, t, [sp, t](int pfi, int pi, const std::string& nm) { if (sp) sp->pickPluginParam(t, pfi, pi, nm, -1); }))
            m.addSubMenu(info.reach.size() == 1 ? util::utf8(info.reach[0].name) : juce::String("Plug-ins on this track's MIDI"), plug, laneCount(t) < mt::kAutoLanes);
        else
            m.addSubMenu("Plug-in parameters", plug);
        if (!info.engine.empty()) {
            juce::PopupMenu add;
            addParamItems(add, t, [sp, t](const std::string& id) { if (sp) sp->addLane(t, id); });
            m.addSubMenu("MAX engine parameters", add, canAdd);
        }
        m.addItem("Read the plug-ins' parameters from Reaper", act([](PatternGrid& g) {
            g.proc_.requestCatalog();
            g.status("Asked Reaper for the plug-ins' parameters");
        }));
    }

    m.addSectionHeader("EDIT");
    m.addItem("Copy lane", act([sel](PatternGrid& g) { sel(g); g.copySel(false); }));
    m.addItem("Cut lane", act([sel](PatternGrid& g) { sel(g); g.copySel(true); }));
    m.addItem("Paste into this lane", !clip_.empty(), false, act([t, lf](PatternGrid& g) { g.hasSel_ = false; g.cur_ = {t, lf, 0}; g.paste(); }));
    m.addItem("Clear lane", act([t, lf](PatternGrid& g) {
        g.laneTool(t, laneName(lf) + " cleared", [t, lf](mt::Pattern& p) { mt::lanes::clear(p, t, toolLane(lf)); });
    }));
    if (fieldKind(lf) == 3 || isFxCmd(lf))
        m.addItem("Interpolate lane (first to last value)", act([t, lf](PatternGrid& g) {
            g.selectLane(t, isFxCmd(lf) ? lf + 1 : lf, false);
            g.interpolate();
        }));
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition());
}

void PatternGrid::showCellMenu(int t, int f, int row) {
    juce::Component::SafePointer<PatternGrid> sp(this);
    auto act = [sp](std::function<void(PatternGrid&)> fn) { return [sp, fn] { if (sp) fn(*sp); }; };
    juce::PopupMenu m;
    if (isFx(f)) {
        const auto* st = pat_.get(t, row);
        const char* cur = st ? fxOf(*st, f) : "";
        m.addSectionHeader(laneName(f) + " COMMAND, ROW " + juce::String(row));
        juce::PopupMenu appOnly;
        for (const auto& c : fxinfo::commands()) {
            const std::string code = c.code;
            const bool ticked = cur[0] == c.code[0] && cur[1] == c.code[1];
            auto fn = act([t, f, row, code](PatternGrid& g) { g.setFxCommand(t, f, row, code.c_str()); g.describeCursor(); });
            const auto text = juce::String(c.code) + "  " + c.label + "  -  " + c.hint;
            if (c.plays) m.addItem(text, true, ticked, fn);
            else appOnly.addItem(text, true, ticked, fn);
        }
        m.addSubMenu("Web app only (not played here)", appOnly);
        m.addItem("No command", cur[0] != 0, false, act([t, f, row](PatternGrid& g) { g.setFxCommand(t, f, row, ""); }));
        m.addSeparator();
    }
    m.addItem("Copy", act([](PatternGrid& g) { g.copySel(false); }));
    m.addItem("Cut", act([](PatternGrid& g) { g.copySel(true); }));
    m.addItem("Paste", !clip_.empty(), false, act([](PatternGrid& g) { g.paste(); }));
    m.addItem("Clear", act([](PatternGrid& g) { g.clearField(false); }));
    m.addItem("Interpolate selection", hasSel_, false, act([](PatternGrid& g) { g.interpolate(); }));
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition());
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
        if (lower == 'i') { interpolate(); return true; }
        if (lower == 'l') { selectLane(cur_.track, cur_.field, false); return true; }
        if (lower == 'a') {
            // the whole track; again: every track
            const auto s = selection();
            const bool wholeTrack = hasSel_ && s.t0 == s.t1 && s.i0 == 0 && s.i1 == int(fieldsOf(s.t0).size()) - 1 && s.r0 == 0 &&
                                    s.r1 == pat_.length - 1;
            if (wholeTrack && !tracks_.empty()) {
                anchor_ = {0, Note, 0};
                cur_ = {int(tracks_.size()) - 1, fieldsOf(int(tracks_.size()) - 1).back(), juce::jmax(0, pat_.length - 1)};
                hasSel_ = true;
                ensureVisible();
                repaint();
                if (onTrackChanged) onTrackChanged();
                status("All tracks selected");
            } else {
                selectTrack(cur_.track, false);
            }
            return true;
        }
        if (code == juce::KeyPress::upKey) { transpose(shift ? 12 : 1); return true; }
        if (code == juce::KeyPress::downKey) { transpose(shift ? -12 : -1); return true; }
        return false;
    }
    if (code == juce::KeyPress::upKey) { moveCursor(-1, 0, shift); return true; }
    if (code == juce::KeyPress::downKey) { moveCursor(1, 0, shift); return true; }
    if (code == juce::KeyPress::leftKey) { moveCursor(0, -1, shift); return true; }
    if (code == juce::KeyPress::rightKey) { moveCursor(0, 1, shift); return true; }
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
    const bool right = e.mods.isPopupMenu();
    // header
    if (e.y < headerH() && e.x >= rowNumW()) {
        const int t = trackAt(e.x);
        if (t < 0 || t >= int(tracks_.size())) return;
        const int x = int(trackX(t)), w = int(charW_ * float(trackChars(t)));
        if (e.y < laneRowY()) {
            // M / S buttons
            const int xr = x + w - 2;
            if (!right && e.x >= xr - 40 && e.y > 8 && e.y < laneRowY() - 4) {
                const bool mute = e.x < xr - 20;
                proc_.edit([&](mt::Song& s) {
                    if (t >= s.trackCount()) return;
                    if (mute) s.tracks[size_t(t)].mute = !s.tracks[size_t(t)].mute;
                    else s.tracks[size_t(t)].solo = !s.tracks[size_t(t)].solo;
                });
                refresh();
                return;
            }
            if (right) {
                if (t != cur_.track) { cur_.track = t; if (!hasField(t, cur_.field)) cur_.field = Note; if (onTrackChanged) onTrackChanged(); repaint(); }
                showHeaderMenu(t, -1);
            } else {
                selectTrack(t, e.mods.isShiftDown());
            }
            return;
        }
        // the lane-name row
        if ((!tracks_[size_t(t)].engine.empty() || tracks_[size_t(t)].ext) && laneCount(t) < mt::kAutoLanes && e.x >= x + w - 2 - int(charW_ * 1.6f)) {
            juce::PopupMenu add;
            add.addSectionHeader("ADD AN AUTOMATION LANE: TRACK " + juce::String(t + 1));
            juce::Component::SafePointer<PatternGrid> sp(this);
            if (tracks_[size_t(t)].ext) {
                addPluginParamItems(add, t, [sp, t](int fi, int pi, const std::string& nm) { if (sp) sp->pickPluginParam(t, fi, pi, nm, -1); });
                juce::PopupMenu linked;
                addParamItems(linked, t, [sp, t](const std::string& id) { if (sp) sp->addLane(t, id); });
                add.addSubMenu("Linked parameters (side panel)", linked);
            } else {
                addParamItems(add, t, [sp, t](const std::string& id) { if (sp) sp->addLane(t, id); });
            }
            add.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition());
            return;
        }
        const int f = fieldAt(t, e.x);
        if (right) showHeaderMenu(t, f);
        else {
            const int lf = cmdOf(f);
            selectLane(t, lf, e.mods.isShiftDown());
            if (isFxCmd(lf)) { cur_.field = lf + 1; repaint(); }  // the command lane and its value lane together
        }
        return;
    }
    Cursor c;
    if (!hitTest(e.getPosition(), c)) return;
    const int oldTrack = cur_.track;
    if (right) {
        if (!inSelection(c.track, c.field, c.row)) { hasSel_ = false; anchor_ = c; cur_ = c; }
        repaint();
        if (cur_.track != oldTrack && onTrackChanged) onTrackChanged();
        showCellMenu(c.track, c.field, c.row);
        return;
    }
    if (e.mods.isShiftDown()) {
        if (!hasSel_) { anchor_ = cur_; hasSel_ = true; }
    } else {
        hasSel_ = false;
        anchor_ = c;
    }
    cur_ = c;
    repaint();
    describeCursor();
    if (cur_.track != oldTrack && onTrackChanged) onTrackChanged();
}

void PatternGrid::mouseDrag(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu() || e.getMouseDownY() < headerH()) return;
    Cursor c;
    if (!hitTest(e.getPosition(), c)) return;
    if (c.track != cur_.track || c.row != cur_.row || c.field != cur_.field) {
        hasSel_ = true;
        cur_ = c;
        ensureVisible();
        repaint();
    }
}

void PatternGrid::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    if (single_ && (e.mods.isShiftDown() || std::abs(w.deltaX) > std::abs(w.deltaY))) {  // the 1-track view: lanes sideways
        const float d = std::abs(w.deltaX) > std::abs(w.deltaY) ? w.deltaX : w.deltaY;
        firstLane_ = juce::jlimit(0, juce::jmax(0, laneCount(0) - lanesFit(0)), firstLane_ + (d < 0 ? 1 : -1));
    } else if (e.mods.isShiftDown() || std::abs(w.deltaX) > std::abs(w.deltaY)) {
        const float d = std::abs(w.deltaX) > std::abs(w.deltaY) ? w.deltaX : w.deltaY;
        firstTrack_ = juce::jlimit(0, juce::jmax(0, int(tracks_.size()) - 1), firstTrack_ + (d < 0 ? 1 : -1));
    } else {
        const int rows = juce::jmax(1, int(std::abs(w.deltaY) * 12.f));
        firstRow_ = juce::jlimit(0, juce::jmax(0, pat_.length - visibleRows()), firstRow_ + (w.deltaY < 0 ? rows : -rows));
    }
    repaint();
}
