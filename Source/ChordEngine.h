#pragma once
// ChordDeck chord engine: music theory, key detection, progression generation,
// voicing and rhythm. Pure C++ with no GUI or audio code, so it is easy to test.

#include <juce_core/juce_core.h>
#include <array>
#include <vector>
#include <map>
#include <cmath>
#include <algorithm>

namespace cd
{
//==============================================================================
struct Note
{
    double start = 0.0, length = 0.25;   // in beats (quarter notes)
    int pitch = 60, vel = 100;
};

struct Melody
{
    std::vector<Note> notes;
    double lengthBeats = 0.0;            // whole bars
    juce::String source;                 // where it came from (shown in the GUI)
    bool isEmpty() const { return notes.empty(); }
};

//==============================================================================
enum Mode { modeMajor, modeMinor, modeDorian, modePhrygian, modeLydian, modeMixolydian, modeHarmMinor, numModes };

inline const std::array<int, 7>& modeSteps (int m)
{
    static const std::array<std::array<int, 7>, numModes> t {{
        {{ 0, 2, 4, 5, 7, 9, 11 }},   // major
        {{ 0, 2, 3, 5, 7, 8, 10 }},   // natural minor
        {{ 0, 2, 3, 5, 7, 9, 10 }},   // dorian
        {{ 0, 1, 3, 5, 7, 8, 10 }},   // phrygian
        {{ 0, 2, 4, 6, 7, 9, 11 }},   // lydian
        {{ 0, 2, 4, 5, 7, 9, 10 }},   // mixolydian
        {{ 0, 2, 3, 5, 7, 8, 11 }},   // harmonic minor
    }};
    return t[(size_t) juce::jlimit (0, numModes - 1, m)];
}

inline const char* modeName (int m)
{
    static const char* n[] = { "MAJOR", "MINOR", "DORIAN", "PHRYGIAN", "LYDIAN", "MIXOLYDIAN", "HARM MINOR" };
    return n[juce::jlimit (0, numModes - 1, m)];
}

inline bool modeIsMinorish (int m) { return m == modeMinor || m == modeDorian || m == modePhrygian || m == modeHarmMinor; }

// Spell with flats when the parent major key is a flat key
inline bool useFlats (int tonic, int mode)
{
    static const int parentOffset[] = { 0, 3, 10, 8, 7, 5, 3 };
    const int parent = (tonic + parentOffset[juce::jlimit (0, numModes - 1, mode)]) % 12;
    return parent == 5 || parent == 10 || parent == 3 || parent == 8 || parent == 1;
}

inline juce::String pcName (int pc, bool flats)
{
    static const char* sharp[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    static const char* flat[]  = { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
    pc = ((pc % 12) + 12) % 12;
    return flats ? flat[pc] : sharp[pc];
}

inline bool inScale (int pc, int tonic, int mode)
{
    const int iv = ((pc - tonic) % 12 + 12) % 12;
    for (int s : modeSteps (mode)) if (s == iv) return true;
    return false;
}

//==============================================================================
enum Quality { qMaj, qMin, qDim, qAug, qSus2, qSus4, numQualities };

inline const std::vector<int>& qualityIntervals (int q)
{
    static const std::vector<std::vector<int>> t { { 0, 4, 7 }, { 0, 3, 7 }, { 0, 3, 6 }, { 0, 4, 8 }, { 0, 2, 7 }, { 0, 5, 7 } };
    return t[(size_t) juce::jlimit (0, numQualities - 1, q)];
}

struct Chord
{
    int root = 0;          // pitch class 0..11
    int quality = qMaj;
    bool operator== (const Chord& o) const { return root == o.root && quality == o.quality; }
    bool operator!= (const Chord& o) const { return ! (*this == o); }
};

// Roman numeral relative to the tonic, used for mood weights and display
inline juce::String roman (const Chord& c, int tonic)
{
    static const char* up[] = { "I", "bII", "II", "bIII", "III", "IV", "#IV", "V", "bVI", "VI", "bVII", "VII" };
    const int iv = ((c.root - tonic) % 12 + 12) % 12;
    juce::String s (up[iv]), acc;
    if (s.startsWithChar ('b') || s.startsWithChar ('#')) { acc = s.substring (0, 1); s = s.substring (1); }
    if (c.quality == qMin || c.quality == qDim) s = s.toLowerCase();
    juce::String r = acc + s;
    if (c.quality == qDim) r << "o";
    if (c.quality == qAug) r << "+";
    return r;
}

//==============================================================================
// Key detection (Krumhansl-Schmuckler, duration weighted)
struct KeyGuess { int tonic = 0; int mode = modeMinor; double confidence = 0.0; };

inline KeyGuess detectKey (const Melody& m)
{
    KeyGuess best;
    if (m.notes.empty()) return best;

    std::array<double, 12> h {}, down {};
    for (auto& n : m.notes)
    {
        const double inBar = std::fmod (n.start, 4.0);
        const bool onBar = inBar < 0.05 || inBar > 3.95;
        h[(size_t) (n.pitch % 12)] += std::max (0.1, n.length) * (onBar ? 2.0 : (std::abs (inBar - 2.0) < 0.05 ? 1.3 : 1.0));
        if (onBar) down[(size_t) (n.pitch % 12)] += std::max (0.25, n.length);
    }

    static const double majP[] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    static const double minP[] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };

    auto corr = [&h] (const double* prof, int t)
    {
        double mx = 0, my = 0;
        for (int i = 0; i < 12; ++i) { mx += h[(size_t) i]; my += prof[i]; }
        mx /= 12; my /= 12;
        double sxy = 0, sxx = 0, syy = 0;
        for (int i = 0; i < 12; ++i)
        {
            const double x = h[(size_t) ((i + t) % 12)] - mx, y = prof[i] - my;
            sxy += x * y; sxx += x * x; syy += y * y;
        }
        return sxx > 0 && syy > 0 ? sxy / std::sqrt (sxx * syy) : 0.0;
    };

    const auto& first = *std::min_element (m.notes.begin(), m.notes.end(),
                                           [] (const Note& a, const Note& b) { return a.start < b.start; });
    auto score = [&] (int t, int mm)
    {
        double sc = corr (mm == modeMajor ? majP : minP, t);
        if (first.pitch % 12 == t) sc += 0.03;
        if (mm == modeMinor) sc += 0.005;   // trance leans minor: break near-ties that way
        return sc;
    };
    double bestScore = -10.0;
    for (int t = 0; t < 12; ++t)
        for (int mm : { modeMajor, modeMinor })
        {
            const double sc = score (t, mm);
            if (sc > bestScore) { bestScore = sc; best.tonic = t; best.mode = mm; }
        }

    // relative major/minor share the same notes: let the bar downbeats decide
    const int relT = best.mode == modeMajor ? (best.tonic + 9) % 12 : (best.tonic + 3) % 12;
    const int relM = best.mode == modeMajor ? modeMinor : modeMajor;
    const double relScore = score (relT, relM);
    auto anchor = [&down] (int t, int mm) { return down[(size_t) t] + 0.5 * down[(size_t) ((t + (mm == modeMajor ? 4 : 3)) % 12)]; };
    if (bestScore - relScore < 0.12 && anchor (relT, relM) > anchor (best.tonic, best.mode) * 1.15)
    {
        best.tonic = relT;
        best.mode = relM;
        bestScore = relScore;
    }
    best.confidence = bestScore;
    return best;
}

// Major or minor for a tonic that the user picked by hand
inline int detectModeForTonic (const Melody& m, int tonic)
{
    if (m.notes.empty()) return modeMinor;
    std::array<double, 12> h {};
    for (auto& n : m.notes) h[(size_t) (((n.pitch - tonic) % 12 + 12) % 12)] += std::max (0.1, n.length);
    const double maj = h[4] + h[9] + h[11] * 0.5, mnr = h[3] + h[8] + h[10] * 0.5;
    return maj > mnr * 1.1 ? modeMajor : modeMinor;
}

//==============================================================================
enum Mood { moodBestFit, moodUplifting, moodEpic, moodHappy, moodSad, moodMelancholic, moodDark, moodDreamy, moodTense, numMoods };

inline const char* moodName (int m)
{
    static const char* n[] = { "BEST FIT", "UPLIFTING", "EPIC", "HAPPY", "SAD", "MELANCHOLIC", "DARK", "DREAMY", "TENSE" };
    return n[juce::jlimit (0, numMoods - 1, m)];
}

inline double moodWeight (int mood, const juce::String& r, bool minorKey)
{
    using W = std::map<juce::String, double>;
    // weights for major-family keys (major, lydian, mixolydian)
    static const std::array<W, numMoods> majorT {{
        W {},
        W { { "I", 1.7 }, { "IV", 1.8 }, { "V", 1.6 }, { "vi", 1.9 }, { "ii", 1.0 }, { "iii", 0.8 }, { "bVII", 1.1 }, { "bVI", 1.0 }, { "iv", 0.8 }, { "viio", 0.2 } },
        W { { "vi", 1.8 }, { "IV", 1.9 }, { "I", 1.5 }, { "V", 1.7 }, { "bVI", 1.3 }, { "bVII", 1.4 }, { "ii", 0.9 }, { "iii", 0.8 }, { "viio", 0.2 } },
        W { { "I", 2.0 }, { "IV", 1.9 }, { "V", 1.8 }, { "vi", 1.1 }, { "ii", 1.2 }, { "iii", 0.7 }, { "bVII", 0.8 }, { "viio", 0.2 }, { "iv", 0.5 } },
        W { { "vi", 2.0 }, { "IV", 1.4 }, { "ii", 1.5 }, { "iii", 1.5 }, { "iv", 1.3 }, { "I", 0.9 }, { "V", 0.9 }, { "viio", 0.3 } },
        W { { "vi", 1.7 }, { "IV", 1.5 }, { "iii", 1.5 }, { "ii", 1.3 }, { "iv", 1.5 }, { "I", 1.0 }, { "V", 1.0 }, { "bVI", 1.0 } },
        W { { "vi", 1.9 }, { "iii", 1.5 }, { "iv", 1.6 }, { "bVI", 1.4 }, { "ii", 1.2 }, { "I", 0.6 }, { "IV", 0.8 }, { "V", 0.8 }, { "viio", 0.8 } },
        W { { "I", 1.5 }, { "II", 1.6 }, { "IV", 1.5 }, { "vi", 1.3 }, { "iii", 1.5 }, { "ii", 1.3 }, { "V", 0.8 }, { "bVII", 1.1 }, { "viio", 0.2 } },
        W { { "viio", 1.6 }, { "V", 1.6 }, { "iii", 1.3 }, { "iv", 1.3 }, { "ii", 1.2 }, { "bII", 1.2 }, { "I", 0.7 }, { "IV", 0.8 }, { "#IVo", 1.3 } },
    }};
    // weights for minor-family keys (minor, dorian, phrygian, harmonic minor)
    static const std::array<W, numMoods> minorT {{
        W {},
        W { { "i", 1.6 }, { "bVI", 2.0 }, { "bIII", 1.8 }, { "bVII", 2.0 }, { "iv", 1.2 }, { "v", 0.9 }, { "V", 0.8 }, { "IV", 0.7 }, { "iio", 0.2 } },
        W { { "i", 1.7 }, { "bVI", 2.1 }, { "bIII", 1.5 }, { "bVII", 2.0 }, { "iv", 1.4 }, { "V", 1.1 }, { "v", 0.8 }, { "iio", 0.2 }, { "IV", 0.6 } },
        W { { "bIII", 2.0 }, { "bVI", 1.8 }, { "bVII", 1.9 }, { "i", 1.2 }, { "iv", 0.8 }, { "v", 0.8 }, { "IV", 0.6 }, { "V", 0.7 }, { "iio", 0.2 } },
        W { { "i", 1.9 }, { "iv", 1.8 }, { "bVI", 1.5 }, { "v", 1.3 }, { "bIII", 1.0 }, { "bVII", 1.0 }, { "iio", 0.6 }, { "V", 0.9 } },
        W { { "i", 1.6 }, { "bVI", 1.7 }, { "bIII", 1.4 }, { "bVII", 1.3 }, { "iv", 1.7 }, { "v", 1.5 }, { "IV", 0.8 }, { "V", 0.9 } },
        W { { "i", 2.1 }, { "bII", 1.9 }, { "bVI", 1.6 }, { "iv", 1.6 }, { "v", 1.4 }, { "V", 1.1 }, { "iio", 1.1 }, { "viio", 0.9 }, { "bVII", 0.9 }, { "bIII", 0.7 } },
        W { { "i", 1.3 }, { "bIII", 1.6 }, { "bVI", 1.5 }, { "bVII", 1.4 }, { "iv", 1.2 }, { "IV", 1.3 }, { "v", 1.2 }, { "iio", 0.3 } },
        W { { "i", 1.4 }, { "bII", 2.0 }, { "iio", 1.5 }, { "viio", 1.5 }, { "V", 1.6 }, { "iv", 1.2 }, { "bVI", 1.2 }, { "bIII", 0.7 } },
    }};
    const auto& t = (minorKey ? minorT : majorT)[(size_t) juce::jlimit (0, numMoods - 1, mood)];
    auto it = t.find (r);
    return it != t.end() ? it->second : 1.0;
}

// Name a chord root: flat chords (bIII, bVI...) are spelled with flats
inline juce::String chordRootName (int root, int tonic, int mode)
{
    const int iv = ((root - tonic) % 12 + 12) % 12;
    const bool flatDegree = iv == 1 || iv == 3 || iv == 8 || iv == 10;
    const bool sharpDegree = iv == 6 && mode == modeLydian;
    return pcName (root, sharpDegree ? false : (flatDegree || useFlats (tonic, mode)));
}

//==============================================================================
struct Candidate { Chord chord; bool diatonic = true; };

inline std::vector<Candidate> candidatesFor (int tonic, int mode)
{
    std::vector<Candidate> out;
    const auto& st = modeSteps (mode);
    for (int d = 0; d < 7; ++d)
    {
        const int r = st[(size_t) d];
        const int t3 = (st[(size_t) ((d + 2) % 7)] - r + 12) % 12;
        const int t5 = (st[(size_t) ((d + 4) % 7)] - r + 12) % 12;
        int q = -1;
        if (t3 == 4 && t5 == 7) q = qMaj;
        else if (t3 == 3 && t5 == 7) q = qMin;
        else if (t3 == 3 && t5 == 6) q = qDim;
        else if (t3 == 4 && t5 == 8) q = qAug;
        if (q >= 0) out.push_back ({ { (tonic + r) % 12, q }, true });
    }

    std::vector<std::pair<int, int>> borrowed;
    switch (mode)
    {
        case modeMajor:      borrowed = { { 5, qMin }, { 10, qMaj }, { 8, qMaj }, { 2, qMaj }, { 4, qMaj }, { 3, qMaj } }; break;
        case modeMinor:      borrowed = { { 7, qMaj }, { 5, qMaj }, { 1, qMaj } }; break;
        case modeDorian:     borrowed = { { 7, qMaj }, { 8, qMaj } }; break;
        case modePhrygian:   borrowed = { { 7, qMaj }, { 7, qMin } }; break;
        case modeLydian:     borrowed = { { 5, qMaj }, { 9, qMin } }; break;
        case modeMixolydian: borrowed = { { 5, qMin }, { 7, qMaj } }; break;
        case modeHarmMinor:  borrowed = { { 10, qMaj }, { 3, qMaj }, { 5, qMaj } }; break;
        default: break;
    }
    for (auto [iv, q] : borrowed)
    {
        Chord c { (tonic + iv) % 12, q };
        if (std::none_of (out.begin(), out.end(), [&c] (const Candidate& x) { return x.chord == c; }))
            out.push_back ({ c, false });
    }
    return out;
}

//==============================================================================
// Root-motion preference between two chords
inline double transitionWeight (const Chord& a, const Chord& b, int tonic)
{
    if (a == b) return 0.35;
    const int mv = ((b.root - a.root) % 12 + 12) % 12;
    double w = 1.0;
    switch (mv)
    {
        case 5:  w = 1.45; break;   // down a fifth (strongest)
        case 7:  w = 1.15; break;   // up a fifth
        case 8: case 9: w = 1.25; break;   // down a third
        case 3: case 4: w = 1.05; break;   // up a third
        case 2:  w = 1.2;  break;   // up a step (bVI -> bVII)
        case 10: w = 1.15; break;   // down a step
        case 1: case 11: w = 0.85; break;
        case 6:  w = 0.55; break;   // tritone
        case 0:  w = 0.7;  break;   // same root, different quality
        default: break;
    }
    // dominant chords want to resolve home
    const int ia = ((a.root - tonic) % 12 + 12) % 12;
    if ((ia == 7 && a.quality == qMaj) || a.quality == qDim)
        if (b.root == tonic) w *= 1.5;
    return w;
}

//==============================================================================
struct Settings
{
    int tonic = 9, mode = modeMinor, mood = moodBestFit;
    int bars = 8, perBar = 1;
    int complexity = 2;       // 1..5
    int rhythm = 0;           // 0 auto, 1 held, 2 half, 3 pulse, 4 offbeat, 5 gate, 6 synco
    int fit = 70;             // 0..100 how strongly chords follow the melody
    int octave = 0;           // -2..+2
    int velocity = 100;
    bool bass = true;
    int seed = 1;
};

enum Rhythm { rhAuto, rhHeld, rhHalf, rhPulse, rhOffbeat, rhGate, rhSynco, numRhythms };

inline const char* rhythmName (int r)
{
    static const char* n[] = { "AUTO", "HELD", "HALF", "PULSE", "OFFBEAT", "GATE", "SYNCO" };
    return n[juce::jlimit (0, numRhythms - 1, r)];
}

struct Event
{
    double start = 0, length = 0;
    int pitch = 60, vel = 100;
    bool bass = false;
    int slot = 0;
};

struct SlotResult
{
    Chord chord;
    std::vector<int> intervals;    // chord tones above root (incl. extensions)
    std::vector<int> voicing;      // MIDI notes
    int bassNote = -1;
    juce::String name, numeral;
    bool locked = false;
};

struct Result
{
    std::vector<SlotResult> slots;
    std::vector<Event> events;
    double totalBeats = 32.0;
    double slotBeats = 4.0;
    int rhythmUsed = rhHeld;
};

//==============================================================================
class Engine
{
public:
    // Melody weight per pitch class in every slot
    static std::vector<std::array<double, 12>> slotProfiles (const Melody& m, int numSlots, double slotBeats)
    {
        std::vector<std::array<double, 12>> prof ((size_t) numSlots);
        for (auto& p : prof) p.fill (0.0);
        if (m.notes.empty() || m.lengthBeats <= 0.0) return prof;

        const double total = numSlots * slotBeats;
        const int reps = (int) std::ceil (total / m.lengthBeats - 1.0e-9);
        for (int r = 0; r < reps; ++r)
            for (auto& n : m.notes)
            {
                const double s = n.start + r * m.lengthBeats, e = s + std::max (0.05, n.length);
                if (s >= total) continue;
                for (int k = std::max (0, (int) std::floor (s / slotBeats)); k < numSlots; ++k)
                {
                    const double a = k * slotBeats, b = a + slotBeats;
                    if (a >= e) break;
                    const double ov = std::min (b, e) - std::max (a, s);
                    if (ov <= 0) continue;
                    double w = ov;
                    if ((s >= a - 1.0e-6 && s < a + 0.26) || (s < a && e > a + 0.25)) w *= 1.7;   // heard on the downbeat
                    else if (std::fmod (s - a, 1.0) < 0.01) w *= 1.2;                              // on a beat
                    prof[(size_t) k][(size_t) (n.pitch % 12)] += w;
                }
            }
        return prof;
    }

    // -1 (clashes) .. +1 (every melody note is a chord tone)
    static double fitScore (const std::vector<int>& chordPcs, const std::array<double, 12>& prof, int tonic, int mode)
    {
        double total = 0, s = 0;
        for (int pc = 0; pc < 12; ++pc)
        {
            const double w = prof[(size_t) pc];
            if (w <= 0) continue;
            total += w;
            bool tone = false, semiAbove = false, semiBelow = false;
            for (int t : chordPcs)
            {
                if (t == pc) tone = true;
                if ((t + 1) % 12 == pc) semiAbove = true;
                if ((t + 11) % 12 == pc) semiBelow = true;
            }
            if (tone)                       s += w;
            else if (semiAbove)             s -= 0.9 * w;
            else if (semiBelow)             s -= 0.35 * w;
            else if (inScale (pc, tonic, mode)) s -= 0.05 * w;
            else                            s -= 0.5 * w;
        }
        return total > 0 ? s / total : 0.0;
    }

    static std::vector<int> pcsOf (const Chord& c)
    {
        std::vector<int> v;
        for (int i : qualityIntervals (c.quality)) v.push_back ((c.root + i) % 12);
        return v;
    }

    //--------------------------------------------------------------------------
    Result generate (const Melody& melody, const Settings& s, const std::map<int, Chord>& locks) const
    {
        Result res;
        const int perBar = juce::jlimit (1, 2, s.perBar);
        const int n = juce::jlimit (1, 64, s.bars * perBar);
        res.slotBeats = 4.0 / perBar;
        res.totalBeats = s.bars * 4.0;

        const auto cands = candidatesFor (s.tonic, s.mode);
        const auto prof = slotProfiles (melody, n, res.slotBeats);
        const bool hasMelody = ! melody.isEmpty();
        const double fitW = hasMelody ? (0.3 + 4.0 * s.fit / 100.0) * (s.mood == moodBestFit ? 1.5 : 1.0) : 0.0;

        // local score table [slot][cand]
        std::vector<std::vector<double>> local ((size_t) n, std::vector<double> (cands.size()));
        for (int k = 0; k < n; ++k)
            for (size_t c = 0; c < cands.size(); ++c)
            {
                const auto& cd = cands[c];
                const double mw = moodWeight (s.mood, roman (cd.chord, s.tonic), modeIsMinorish (s.mode));
                double sc = fitW * fitScore (pcsOf (cd.chord), prof[(size_t) k], s.tonic, s.mode) + 1.6 * std::log (mw);
                if (! cd.diatonic) sc -= mw >= 1.3 ? 0.3 : 0.75;
                if (cd.chord.quality == qDim || cd.chord.quality == qAug) sc -= mw > 1.2 ? 0.2 : 0.8;
                local[(size_t) k][c] = sc;
            }

        auto lockedIndex = [&] (int k) -> int
        {
            auto it = locks.find (k);
            if (it == locks.end()) return -1;
            for (size_t c = 0; c < cands.size(); ++c) if (cands[c].chord == it->second) return (int) c;
            return -2;   // locked chord outside the candidate list
        };

        juce::Random rnd ((juce::int64) s.seed * 7919 + 17);
        const int tries = s.mood == moodBestFit ? 160 : 60;
        const double noise = s.mood == moodBestFit ? 0.35 : 0.9;
        const int half = (s.bars >= 8 && n % 2 == 0) ? n / 2 : 0;
        const bool repeatHalves = half > 0 && rnd.nextFloat() < 0.75f;

        std::vector<Chord> best;
        double bestTotal = -1.0e9;

        for (int t = 0; t < tries; ++t)
        {
            std::vector<Chord> prog ((size_t) n);
            double total = 0.0;
            for (int k = 0; k < n; ++k)
            {
                const int li = lockedIndex (k);
                if (li == -2) { prog[(size_t) k] = locks.at (k); continue; }
                if (li >= 0)  { prog[(size_t) k] = cands[(size_t) li].chord; total += local[(size_t) k][(size_t) li]; continue; }

                if (repeatHalves && k >= half && rnd.nextFloat() < 0.7f)
                {
                    const auto& c = prog[(size_t) (k - half)];
                    prog[(size_t) k] = c;
                    for (size_t ci = 0; ci < cands.size(); ++ci)
                        if (cands[ci].chord == c) total += local[(size_t) k][ci];
                    continue;
                }

                // softmax sample
                std::vector<double> logit (cands.size());
                double mx = -1.0e9;
                for (size_t c = 0; c < cands.size(); ++c)
                {
                    double l = local[(size_t) k][c];
                    if (k > 0) l += 1.3 * std::log (transitionWeight (prog[(size_t) k - 1], cands[c].chord, s.tonic));
                    if (k == 0 && cands[c].chord.root == s.tonic) l += 0.6;
                    logit[c] = l / 0.55;
                    mx = std::max (mx, logit[c]);
                }
                double sum = 0;
                for (auto& l : logit) { l = std::exp (l - mx); sum += l; }
                double pick = rnd.nextDouble() * sum;
                size_t chosen = 0;
                for (; chosen + 1 < cands.size(); ++chosen) { pick -= logit[chosen]; if (pick <= 0) break; }
                prog[(size_t) k] = cands[chosen].chord;
                total += local[(size_t) k][chosen];
            }

            // whole-progression score
            for (int k = 1; k < n; ++k) total += 1.3 * std::log (transitionWeight (prog[(size_t) k - 1], prog[(size_t) k], s.tonic));
            if (n > 1) total += 0.8 * std::log (transitionWeight (prog[(size_t) n - 1], prog[0], s.tonic));   // loops back nicely
            if (prog[0].root == s.tonic) total += 1.2;
            std::vector<Chord> distinct;
            for (auto& c : prog) if (std::find (distinct.begin(), distinct.end(), c) == distinct.end()) distinct.push_back (c);
            const int want = std::min (n, perBar == 2 ? 4 : 3);
            if ((int) distinct.size() < want) total -= 1.5 * (want - (int) distinct.size());
            if ((int) distinct.size() > 6) total -= 0.4 * ((int) distinct.size() - 6);
            total += noise * (rnd.nextDouble() * 2.0 - 1.0) * std::sqrt ((double) n);

            if (total > bestTotal) { bestTotal = total; best = prog; }
        }

        res.slots.resize ((size_t) n);
        for (int k = 0; k < n; ++k)
        {
            auto& sl = res.slots[(size_t) k];
            sl.chord = best[(size_t) k];
            sl.locked = locks.count (k) > 0;
        }
        decorate (res, prof, s, melody);
        return res;
    }

    // Best alternative chords for one slot (for the swap row)
    std::vector<Chord> alternatives (const Result& r, const Melody& melody, const Settings& s, int slot, int count) const
    {
        std::vector<Chord> out;
        const int n = (int) r.slots.size();
        if (slot < 0 || slot >= n) return out;
        const auto prof = slotProfiles (melody, n, r.slotBeats);
        const bool hasMelody = ! melody.isEmpty();
        const double fitW = hasMelody ? 0.3 + 4.0 * s.fit / 100.0 : 0.0;

        std::vector<std::pair<double, Chord>> scored;
        auto addCand = [&] (const Chord& c, bool diatonic)
        {
            if (c == r.slots[(size_t) slot].chord) return;
            for (auto& x : scored) if (x.second == c) return;
            const double mw = moodWeight (s.mood, roman (c, s.tonic), modeIsMinorish (s.mode));
            double sc = fitW * fitScore (pcsOf (c), prof[(size_t) slot], s.tonic, s.mode) + 1.6 * std::log (mw);
            if (! diatonic) sc -= 0.4;
            if (slot > 0)     sc += std::log (transitionWeight (r.slots[(size_t) slot - 1].chord, c, s.tonic));
            if (slot < n - 1) sc += std::log (transitionWeight (c, r.slots[(size_t) slot + 1].chord, s.tonic));
            scored.push_back ({ sc, c });
        };
        for (auto& c : candidatesFor (s.tonic, s.mode)) addCand (c.chord, c.diatonic);
        // sus versions of the current chord
        const auto cur = r.slots[(size_t) slot].chord;
        if (cur.quality == qMaj || cur.quality == qMin)
        {
            if (inScale (cur.root + 2, s.tonic, s.mode)) addCand ({ cur.root, qSus2 }, true);
            if (inScale (cur.root + 5, s.tonic, s.mode)) addCand ({ cur.root, qSus4 }, true);
        }
        std::sort (scored.begin(), scored.end(), [] (auto& a, auto& b) { return a.first > b.first; });
        for (int i = 0; i < std::min (count, (int) scored.size()); ++i) out.push_back (scored[(size_t) i].second);
        return out;
    }

    // Voice and play an existing chord progression (after a swap or a sound/rhythm change)
    Result build (const std::vector<Chord>& prog, const std::map<int, Chord>& locks, const Melody& melody, const Settings& s) const
    {
        Result res;
        const int perBar = juce::jlimit (1, 2, s.perBar);
        res.slotBeats = 4.0 / perBar;
        res.totalBeats = s.bars * 4.0;
        res.slots.resize (prog.size());
        for (size_t k = 0; k < prog.size(); ++k)
        {
            res.slots[k].chord = prog[k];
            res.slots[k].locked = locks.count ((int) k) > 0;
        }
        const auto prof = slotProfiles (melody, (int) prog.size(), res.slotBeats);
        decorate (res, prof, s, melody);
        return res;
    }

private:
    //--------------------------------------------------------------------------
    static int seventhInterval (const Chord& c, int tonic, int mode)
    {
        const int iv = ((c.root - tonic) % 12 + 12) % 12;
        switch (c.quality)
        {
            case qMaj:
                if (inScale (c.root, tonic, mode) && inScale (c.root + 4, tonic, mode) && inScale (c.root + 7, tonic, mode))
                    return inScale (c.root + 11, tonic, mode) ? 11 : 10;
                return (iv == 7 || iv == 2 || iv == 4) ? 10 : 11;
            case qMin:  return 10;
            case qDim:  return inScale (c.root + 9, tonic, mode) && ! inScale (c.root + 10, tonic, mode) ? 9 : 10;
            case qSus4: return 10;
            default:    return -1;
        }
    }

    static juce::String suffixFor (int quality, int seventh, bool ninth)
    {
        switch (quality)
        {
            case qMaj:
                if (seventh == 10) return ninth ? "9" : "7";
                if (seventh == 11) return ninth ? "maj9" : "maj7";
                return ninth ? "add9" : "";
            case qMin:
                if (seventh > 0) return ninth ? "m9" : "m7";
                return ninth ? "m(add9)" : "m";
            case qDim:
                if (seventh == 9)  return "dim7";
                if (seventh == 10) return "m7b5";
                return "dim";
            case qAug:  return "+";
            case qSus2: return "sus2";
            case qSus4: return seventh > 0 ? "7sus4" : "sus4";
            default:    return "";
        }
    }

    static int autoRhythm (int complexity)
    {
        static const int r[] = { rhHeld, rhHeld, rhHalf, rhSynco, rhOffbeat, rhGate };
        return r[juce::jlimit (0, 5, complexity)];
    }

    struct Hit { double start, len; int accent; };

    // rhythm for one bar (4 beats)
    static std::vector<Hit> barPattern (int rh)
    {
        switch (rh)
        {
            case rhHalf:    return { { 0, 1.9, 1 }, { 2, 1.9, 0 } };
            case rhPulse:   return { { 0, 0.85, 1 }, { 1, 0.85, 0 }, { 2, 0.85, 0 }, { 3, 0.85, 0 } };
            case rhOffbeat: return { { 0.5, 0.4, 0 }, { 1.5, 0.4, 0 }, { 2.5, 0.4, 0 }, { 3.5, 0.4, 0 } };
            case rhGate:
            {
                std::vector<Hit> h;
                static const int on[] = { 1, 1, 0, 1, 1, 0, 1, 1, 1, 0, 1, 1, 1, 0, 1, 1 };
                for (int i = 0; i < 16; ++i)
                    if (on[i]) h.push_back ({ i * 0.25, 0.18, i % 4 == 0 ? 1 : (i % 2 ? -1 : 0) });
                return h;
            }
            case rhSynco:   return { { 0, 1.4, 1 }, { 1.5, 1.4, 0 }, { 3, 0.9, 0 } };
            case rhHeld: default: return { { 0, 3.95, 1 } };
        }
    }

    static std::vector<Hit> bassPattern (int rh)
    {
        switch (rh)
        {
            case rhOffbeat: case rhGate: return { { 0.5, 0.4, 0 }, { 1.5, 0.4, 0 }, { 2.5, 0.4, 0 }, { 3.5, 0.4, 0 } };
            case rhPulse:   return { { 0, 0.85, 1 }, { 1, 0.85, 0 }, { 2, 0.85, 0 }, { 3, 0.85, 0 } };
            case rhSynco:   return { { 0, 1.4, 1 }, { 1.5, 1.4, 0 }, { 3, 0.9, 0 } };
            case rhHalf:    return { { 0, 1.9, 1 }, { 2, 1.9, 0 } };
            default:        return { { 0, 3.95, 1 } };
        }
    }

    static std::vector<int> voice (const std::vector<int>& intervals, int root, const std::vector<int>& prev, int center, bool spread)
    {
        std::vector<int> pcs;
        for (int i : intervals) pcs.push_back ((root + i) % 12);
        std::vector<int> best;
        double bestCost = 1.0e9;
        const int nn = (int) pcs.size();
        for (int rot = 0; rot < nn; ++rot)
            for (int low = center - 9; low <= center + 4; ++low)
            {
                if (((low % 12) + 12) % 12 != pcs[(size_t) rot]) continue;
                std::vector<int> v { low };
                for (int j = 1; j < nn; ++j)
                {
                    int p = v.back() + 1;
                    while (((p % 12) + 12) % 12 != pcs[(size_t) ((rot + j) % nn)]) ++p;
                    v.push_back (p);
                }
                if (spread && nn >= 4)
                {
                    v[(size_t) nn - 2] -= 12;   // drop-2 voicing
                    std::sort (v.begin(), v.end());
                }
                double cost = 0;
                double mean = 0;
                for (int p : v) mean += p;
                mean /= v.size();
                cost += 0.25 * std::abs (mean - (center + 3));
                if (! prev.empty())
                {
                    for (int p : v)
                    {
                        int d = 99;
                        for (int q : prev) d = std::min (d, std::abs (p - q));
                        cost += d;
                    }
                }
                if (v.front() < 47) cost += 4;   // muddy
                if (v.back() > 84) cost += 4;
                if (cost < bestCost) { bestCost = cost; best = v; }
            }
        return best;
    }

    void decorate (Result& res, const std::vector<std::array<double, 12>>& prof, const Settings& s, const Melody& melody) const
    {
        juce::ignoreUnused (melody);
        const int cx = juce::jlimit (1, 5, s.complexity);
        static const double p7[] = { 0, 0, 0, 0.35, 0.6, 0.85 };
        static const double p9[] = { 0, 0, 0, 0.12, 0.35, 0.6 };
        static const double pSus[] = { 0, 0, 0, 0.1, 0.15, 0.2 };
        double m7 = 0, m9 = 0, mSus = 0;
        if (s.mood == moodDreamy) { m7 = 0.25; m9 = 0.25; }
        if (s.mood == moodEpic)   { mSus = 0.12; m9 = 0.1; }
        if (s.mood == moodHappy || s.mood == moodUplifting) m9 = 0.12;
        if (s.mood == moodSad || s.mood == moodMelancholic) m7 = 0.12;
        if (s.mood == moodDark || s.mood == moodTense) { m7 = -0.15; m9 = -0.2; }

        const int center = 60 + 12 * juce::jlimit (-2, 2, s.octave);
        std::vector<int> prev;

        for (size_t k = 0; k < res.slots.size(); ++k)
        {
            auto& sl = res.slots[k];
            juce::Random r ((juce::int64) s.seed * 131 + (juce::int64) k * 977 + sl.chord.root * 13 + sl.chord.quality);
            const auto& pr = prof[k];
            double tot = 0;
            for (double w : pr) tot += w;
            auto mel = [&] (int pc) { return tot > 0 ? pr[(size_t) (((pc % 12) + 12) % 12)] / tot : 0.0; };
            auto clashes = [&] (int pc)
            {   // melody sits a semitone away from this added tone
                return mel (pc + 1) > 0.2 || mel (pc - 1) > 0.25;
            };

            Chord c = sl.chord;
            // sus substitution (only when the melody doesn't sing the third)
            if (cx >= 3 && (c.quality == qMaj || c.quality == qMin) && mel (c.root + (c.quality == qMaj ? 4 : 3)) < 0.08)
            {
                const bool s2 = inScale (c.root + 2, s.tonic, s.mode), s4 = inScale (c.root + 5, s.tonic, s.mode);
                double p = pSus[cx] + mSus;
                if (mel (c.root + 2) > 0.2 && s2) { if (r.nextDouble() < p + 0.35) c.quality = qSus2; }
                else if (mel (c.root + 5) > 0.2 && s4) { if (r.nextDouble() < p + 0.35) c.quality = qSus4; }
                else if (r.nextDouble() < p) { if (s2 && r.nextBool()) c.quality = qSus2; else if (s4) c.quality = qSus4; }
            }

            std::vector<int> iv (qualityIntervals (c.quality));
            int seventh = -1;
            bool ninth = false;
            if (cx >= 2)
            {
                const int s7 = seventhInterval (c, s.tonic, s.mode);
                if (s7 > 0)
                {
                    const double want = mel (c.root + s7) > 0.15 ? 1.0 : (cx == 2 ? 0.0 : p7[cx] + m7);
                    if (r.nextDouble() < want && ! clashes (c.root + s7)) seventh = s7;
                }
                const bool can9 = (c.quality == qMaj || c.quality == qMin || c.quality == qSus4) && inScale (c.root + 2, s.tonic, s.mode);
                if (can9)
                {
                    const double want = mel (c.root + 2) > 0.15 && cx >= 3 ? 0.8 : (cx == 2 ? 0.0 : p9[cx] + m9);
                    if (r.nextDouble() < want && ! clashes (c.root + 2)) ninth = true;
                }
                if (c.quality == qSus4) ninth = false;
            }
            if (seventh > 0) iv.push_back (seventh);
            if (ninth) iv.push_back (14);

            sl.intervals = iv;
            sl.name = chordRootName (c.root, s.tonic, s.mode) + suffixFor (c.quality, seventh, ninth);
            sl.numeral = roman (sl.chord, s.tonic);
            sl.voicing = voice (iv, c.root, prev, center, cx >= 5);
            prev = sl.voicing;

            int b = c.root + 36 + 12 * juce::jlimit (-2, 2, s.octave);
            while (b < 33 + 12 * s.octave) b += 12;
            sl.bassNote = juce::jlimit (0, 127, b);
        }

        // rhythm
        const int rh = s.rhythm == rhAuto ? autoRhythm (cx) : s.rhythm;
        res.rhythmUsed = rh;
        const auto hits = barPattern (rh);
        const auto bhits = bassPattern (rh);
        res.events.clear();
        for (size_t k = 0; k < res.slots.size(); ++k)
        {
            const auto& sl = res.slots[k];
            const double a = k * res.slotBeats;
            const double barStart = std::floor (a / 4.0 + 1.0e-9) * 4.0;
            const double off = a - barStart;
            auto emit = [&] (const std::vector<Hit>& hs, bool bass)
            {
                for (auto& h : hs)
                {
                    if (h.start < off - 1.0e-9 || h.start >= off + res.slotBeats - 1.0e-9) continue;
                    const double st = barStart + h.start;
                    const double len = std::min (h.len, a + res.slotBeats - st - 0.02);
                    if (len <= 0.01) continue;
                    const int vel = juce::jlimit (1, 127, s.velocity + h.accent * 10 - (bass ? 0 : 0));
                    if (bass) res.events.push_back ({ st, len, sl.bassNote, vel, true, (int) k });
                    else for (int p : sl.voicing) res.events.push_back ({ st, len, juce::jlimit (0, 127, p), vel, false, (int) k });
                }
                // a slot that starts between hits of a sparse pattern still needs a note
                bool any = false;
                for (auto& e : res.events) if (e.slot == (int) k && e.bass == bass) { any = true; break; }
                if (! any)
                {
                    const int vel = juce::jlimit (1, 127, s.velocity);
                    if (bass) res.events.push_back ({ a, res.slotBeats - 0.05, sl.bassNote, vel, true, (int) k });
                    else for (int p : sl.voicing) res.events.push_back ({ a, res.slotBeats - 0.05, p, vel, false, (int) k });
                }
            };
            emit (hits, false);
            if (s.bass) emit (bhits, true);
        }
        std::sort (res.events.begin(), res.events.end(), [] (const Event& x, const Event& y) { return x.start < y.start; });
    }
};

} // namespace cd
