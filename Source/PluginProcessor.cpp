#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    const int barsForChoice[] = { 4, 8, 16 };

    juce::StringArray keyChoices()
    {
        return { "Auto", "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    }

    juce::StringArray modeChoices()
    {
        return { "Auto", "Major", "Minor", "Dorian", "Phrygian", "Lydian", "Mixolydian", "Harmonic Minor" };
    }

    juce::StringArray moodChoices()
    {
        juce::StringArray s;
        for (int i = 0; i < cd::numMoods; ++i) s.add (juce::String (cd::moodName (i)).toLowerCase().replace ("best fit", "Best fit"));
        return s;
    }

    juce::StringArray rhythmChoices()
    {
        juce::StringArray s;
        for (int i = 0; i < cd::numRhythms; ++i) s.add (cd::rhythmName (i));
        return s;
    }

    juce::String encodeProg (const std::vector<cd::Chord>& p)
    {
        juce::StringArray a;
        for (auto& c : p) a.add (juce::String (c.root) + ":" + juce::String (c.quality));
        return a.joinIntoString (",");
    }

    std::vector<cd::Chord> decodeProg (const juce::String& s)
    {
        std::vector<cd::Chord> p;
        for (auto& t : juce::StringArray::fromTokens (s, ",", ""))
        {
            auto parts = juce::StringArray::fromTokens (t, ":", "");
            if (parts.size() == 2) p.push_back ({ juce::jlimit (0, 11, parts[0].getIntValue()), juce::jlimit (0, cd::numQualities - 1, parts[1].getIntValue()) });
        }
        return p;
    }
}

//==============================================================================
ChordDeckProcessor::ChordDeckProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "ChordDeck", createLayout())
{
    for (auto* p : getParameters())
        if (auto* wp = dynamic_cast<juce::AudioProcessorParameterWithID*> (p))
            apvts.addParameterListener (wp->paramID, this);

    playEvents.reserve (8192);
    pending.reserve (16384);
    auditionNotes.reserve (32);
    seed = juce::Random::getSystemRandom().nextInt ({ 1, 99999 });
    rebuild();
    startTimerHz (15);
}

ChordDeckProcessor::~ChordDeckProcessor()
{
    stopTimer();
    cancelPendingUpdate();
    for (auto* p : getParameters())
        if (auto* wp = dynamic_cast<juce::AudioProcessorParameterWithID*> (p))
            apvts.removeParameterListener (wp->paramID, this);
}

juce::AudioProcessorValueTreeState::ParameterLayout ChordDeckProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "key", 1 },        "Key",        keyChoices(), 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "mode", 1 },       "Mode",       modeChoices(), 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "mood", 1 },       "Mood",       moodChoices(), 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "bars", 1 },       "Bars",       StringArray { "4", "8", "16" }, 1));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "perbar", 1 },     "Chords Per Bar", StringArray { "1", "2" }, 0));
    l.add (std::make_unique<AudioParameterInt>    (ParameterID { "complexity", 1 }, "Complexity", 1, 5, 2));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "rhythm", 1 },     "Rhythm",     rhythmChoices(), 0));
    l.add (std::make_unique<AudioParameterInt>    (ParameterID { "fit", 1 },        "Melody Fit", 0, 100, 70));
    l.add (std::make_unique<AudioParameterInt>    (ParameterID { "octave", 1 },     "Octave",     -2, 2, 0));
    l.add (std::make_unique<AudioParameterInt>    (ParameterID { "velocity", 1 },   "Velocity",   30, 127, 100));
    l.add (std::make_unique<AudioParameterBool>   (ParameterID { "bass", 1 },       "Bass Note",  true));
    l.add (std::make_unique<AudioParameterBool>   (ParameterID { "thru", 1 },       "My Notes Thru", true));
    l.add (std::make_unique<AudioParameterBool>   (ParameterID { "play", 1 },       "Play Chords", true));
    l.add (std::make_unique<AudioParameterInt>    (ParameterID { "chordch", 1 },    "Chord Channel", 1, 16, 1));
    l.add (std::make_unique<AudioParameterInt>    (ParameterID { "bassch", 1 },     "Bass Channel",  1, 16, 1));
    return l;
}

void ChordDeckProcessor::setParam (const char* id, float v)
{
    if (auto* p = apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (v));
        p->endChangeGesture();
    }
}

//==============================================================================
cd::Settings ChordDeckProcessor::readSettings()
{
    cd::Settings s;
    const int key = (int) param ("key"), mode = (int) param ("mode");
    cd::KeyGuess g;
    if (! melody.isEmpty()) g = cd::detectKey (melody);
    else { g.tonic = 9; g.mode = cd::modeMinor; }

    s.tonic = key == 0 ? g.tonic : key - 1;
    if (mode == 0) s.mode = key == 0 ? g.mode : (melody.isEmpty() ? cd::modeMinor : cd::detectModeForTonic (melody, s.tonic));
    else           s.mode = juce::jlimit (0, cd::numModes - 1, mode - 1);

    s.mood       = juce::jlimit (0, cd::numMoods - 1, (int) param ("mood"));
    s.bars       = barsForChoice[juce::jlimit (0, 2, (int) param ("bars"))];
    s.perBar     = (int) param ("perbar") + 1;
    s.complexity = juce::jlimit (1, 5, (int) param ("complexity"));
    s.rhythm     = juce::jlimit (0, cd::numRhythms - 1, (int) param ("rhythm"));
    s.fit        = (int) param ("fit");
    s.octave     = (int) param ("octave");
    s.velocity   = (int) param ("velocity");
    s.bass       = param ("bass") > 0.5f;
    s.seed       = seed;
    return s;
}

void ChordDeckProcessor::rebuild()
{
    settings = readSettings();

    const GenKey key { settings.tonic, settings.mode, settings.mood, settings.bars, settings.perBar, settings.fit, melodyVersion };
    const bool structural = settings.bars != lastGenKey.bars || settings.perBar != lastGenKey.perBar;
    const bool keyChanged = settings.tonic != lastGenKey.tonic || settings.mode != lastGenKey.mode;
    const int numSlots = settings.bars * settings.perBar;

    if (forceGenerate || ! (key == lastGenKey) || (int) progression.size() != numSlots)
    {
        forceGenerate = false;
        if (structural || keyChanged || (int) progression.size() != numSlots) locks.clear();
        result = engine.generate (melody, settings, locks);
        progression.clear();
        for (auto& sl : result.slots) progression.push_back (sl.chord);
        lastGenKey = key;
    }
    else
    {
        result = engine.build (progression, locks, melody, settings);
    }

    {
        const juce::SpinLock::ScopedLockType sl (playLock);
        playEvents = result.events;
        playTotalBeats = result.totalBeats;
        playSlotBeats = result.slotBeats;
        slotNotes.resize (result.slots.size());
        for (size_t k = 0; k < result.slots.size(); ++k)
        {
            auto& v = slotNotes[k];
            v = result.slots[k].voicing;
            if (settings.bass && result.slots[k].bassNote >= 0) v.push_back (1000 + result.slots[k].bassNote);
        }
    }
    ++resultVersion;
}

void ChordDeckProcessor::parameterChanged (const juce::String& id, float)
{
    if (id == "thru" || id == "play" || id == "chordch" || id == "bassch") return;
    triggerAsyncUpdate();
}

void ChordDeckProcessor::handleAsyncUpdate() { rebuild(); }

void ChordDeckProcessor::timerCallback()
{
    if (listenAutoStop.exchange (false) && listening.load())
        stopListening();
}

//==============================================================================
void ChordDeckProcessor::pushHistory()
{
    history.push_back ({ seed, progression, locks });
    if (history.size() > 64) history.erase (history.begin());
}

void ChordDeckProcessor::newIdea()
{
    handleUpdateNowIfNeeded();
    pushHistory();
    seed = juce::Random::getSystemRandom().nextInt ({ 1, 99999 });
    forceGenerate = true;   // new progression; locked chords stay
    rebuild();
}

void ChordDeckProcessor::goBack()
{
    if (history.empty()) return;
    auto h = history.back();
    history.pop_back();
    seed = h.seed;
    locks = h.locks;
    progression = h.progression;
    rebuild();
}

void ChordDeckProcessor::setChord (int slot, cd::Chord c)
{
    if (slot < 0 || slot >= (int) progression.size()) return;
    pushHistory();
    progression[(size_t) slot] = c;
    locks[slot] = c;
    rebuild();
}

void ChordDeckProcessor::toggleLock (int slot)
{
    if (slot < 0 || slot >= (int) progression.size()) return;
    if (locks.count (slot)) locks.erase (slot);
    else locks[slot] = progression[(size_t) slot];
    rebuild();
}

std::vector<cd::Chord> ChordDeckProcessor::alternatives (int slot, int count) const
{
    return engine.alternatives (result, melody, settings, slot, count);
}

juce::String ChordDeckProcessor::chordName (const cd::Chord& c) const
{
    static const char* suf[] = { "", "m", "dim", "+", "sus2", "sus4" };
    return cd::chordRootName (c.root, settings.tonic, settings.mode) + suf[juce::jlimit (0, cd::numQualities - 1, c.quality)];
}

//==============================================================================
void ChordDeckProcessor::setMelody (const cd::Melody& m)
{
    pushHistory();
    melody = m;
    // whole bars, at least one
    double bars = std::ceil (melody.lengthBeats / 4.0 - 1.0e-6);
    double lastEnd = 0;
    for (auto& n : melody.notes) lastEnd = std::max (lastEnd, n.start + n.length);
    if (bars < 1) bars = std::max (1.0, std::ceil (lastEnd / 4.0 - 1.0e-6));
    melody.lengthBeats = juce::jlimit (4.0, 64.0, bars * 4.0);
    ++melodyVersion;
    locks.clear();

    // match the chord length to the melody when it is 4, 8 or 16 bars
    const int mb = (int) (melody.lengthBeats / 4.0);
    if (mb == 4 || mb == 8 || mb == 16)
        setParam ("bars", mb == 4 ? 0.0f : (mb == 8 ? 1.0f : 2.0f));
    handleUpdateNowIfNeeded();
    rebuild();
}

void ChordDeckProcessor::clearMelody()
{
    pushHistory();
    melody = {};
    ++melodyVersion;
    locks.clear();
    rebuild();
}

void ChordDeckProcessor::startListening()
{
    recCount.store (0);
    listenUsedTransport = false;
    listenClock = 0.0;
    listenAutoStop.store (false);
    listening.store (true);
}

void ChordDeckProcessor::stopListening()
{
    listening.store (false);
    const int n = juce::jmin (recCount.load(), maxRec);
    if (n == 0) return;

    double lastT = 0;
    for (int i = 0; i < n; ++i) lastT = std::max (lastT, rec[(size_t) i].start + std::max (0.0, rec[(size_t) i].length));

    cd::Melody m;
    double first = 1.0e9;
    for (int i = 0; i < n; ++i) first = std::min (first, rec[(size_t) i].start);
    const double origin = std::floor (first / 4.0 + 1.0e-6) * 4.0;
    for (int i = 0; i < n; ++i)
    {
        const auto& r = rec[(size_t) i];
        cd::Note note;
        note.start = r.start - origin;
        note.length = r.length > 0 ? r.length : std::max (0.25, lastT - r.start);
        note.pitch = r.pitch;
        note.vel = r.vel;
        m.notes.push_back (note);
    }
    std::sort (m.notes.begin(), m.notes.end(), [] (const cd::Note& a, const cd::Note& b) { return a.start < b.start; });
    double end = 0;
    for (auto& x : m.notes) end = std::max (end, x.start + x.length - 0.1);
    // round up to 1, 2, 4, 8 or 16 bars
    double bars = 1;
    while (bars * 4.0 < end && bars < 16) bars *= 2;
    m.lengthBeats = bars * 4.0;
    m.source = "Played in";
    setMelody (m);
}

bool ChordDeckProcessor::loadMidiFile (const juce::File& f, juce::String& error)
{
    juce::FileInputStream in (f);
    juce::MidiFile mf;
    if (! in.openedOk() || ! mf.readFrom (in)) { error = "CAN'T READ"; return false; }
    const int tpq = mf.getTimeFormat();
    if (tpq <= 0) { error = "SMPTE FILE"; return false; }

    cd::Melody m;
    double endBeats = 0;
    for (int t = 0; t < mf.getNumTracks(); ++t)
    {
        juce::MidiMessageSequence seq (*mf.getTrack (t));
        seq.updateMatchedPairs();
        for (int i = 0; i < seq.getNumEvents(); ++i)
        {
            auto* e = seq.getEventPointer (i);
            const auto& msg = e->message;
            if (msg.isEndOfTrackMetaEvent()) endBeats = std::max (endBeats, msg.getTimeStamp() / tpq);
            if (! msg.isNoteOn()) continue;
            const double s = msg.getTimeStamp() / tpq;
            const double eb = e->noteOffObject != nullptr ? e->noteOffObject->message.getTimeStamp() / tpq : s + 0.5;
            m.notes.push_back ({ s, std::max (0.05, eb - s), msg.getNoteNumber(), msg.getVelocity() });
        }
    }
    if (m.notes.empty()) { error = "NO NOTES"; return false; }
    std::sort (m.notes.begin(), m.notes.end(), [] (const cd::Note& a, const cd::Note& b) { return a.start < b.start; });

    // shift so the melody starts in bar 1
    const double origin = std::floor (m.notes.front().start / 4.0 + 1.0e-6) * 4.0;
    double lastEnd = 0;
    for (auto& n : m.notes) { n.start -= origin; lastEnd = std::max (lastEnd, n.start + n.length); }
    m.lengthBeats = std::max (lastEnd - 0.1, endBeats - origin);
    m.source = f.getFileNameWithoutExtension();
    setMelody (m);
    return true;
}

bool ChordDeckProcessor::importFromReaper (juce::String& error)
{
    cd::Melody m;
    if (! reaper.getMelodyItem (m, error)) return false;
    setMelody (m);
    return true;
}

//==============================================================================
juce::File ChordDeckProcessor::exportFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("ChordDeck");
}

juce::File ChordDeckProcessor::writeMidiFile (int content, const juce::File& folder)
{
    constexpr int tpq = 960;
    const int chordCh = juce::jlimit (1, 16, (int) param ("chordch"));
    const int bassCh  = juce::jlimit (1, 16, (int) param ("bassch"));
    const double total = result.totalBeats;

    juce::MidiMessageSequence seq;
    seq.addEvent (juce::MidiMessage::textMetaEvent (3, "ChordDeck"), 0);
    seq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0);

    const bool wantChords = content != dragBass;
    const bool wantBass = content != dragChords;
    for (auto& e : result.events)
    {
        if (e.bass ? ! wantBass : ! wantChords) continue;
        const int ch = e.bass ? bassCh : chordCh;
        seq.addEvent (juce::MidiMessage::noteOn (ch, e.pitch, (juce::uint8) e.vel), std::round (e.start * tpq));
        seq.addEvent (juce::MidiMessage::noteOff (ch, e.pitch), std::round ((e.start + e.length) * tpq));
    }
    if (content == dragAll && ! melody.isEmpty())
    {
        for (double off = 0; off < total - 1.0e-6; off += melody.lengthBeats)
            for (auto& n : melody.notes)
            {
                const double s = n.start + off;
                if (s >= total) continue;
                const double e = std::min (total, s + n.length);
                seq.addEvent (juce::MidiMessage::noteOn (chordCh, n.pitch, (juce::uint8) juce::jlimit (1, 127, n.vel)), std::round (s * tpq));
                seq.addEvent (juce::MidiMessage::noteOff (chordCh, n.pitch), std::round (e * tpq));
            }
    }
    seq.addEvent (juce::MidiMessage::endOfTrack(), std::round (total * tpq));
    seq.sort();
    seq.updateMatchedPairs();

    juce::MidiFile file;
    file.setTicksPerQuarterNote (tpq);
    file.addTrack (seq);

    folder.createDirectory();
    static const char* what[] = { "Chords+Bass", "Chords", "Bass", "Chords+Melody" };
    juce::String name = "ChordDeck " + cd::chordRootName (settings.tonic, settings.tonic, settings.mode)
                      + " " + juce::String (cd::modeName (settings.mode)).toLowerCase()
                      + " " + juce::String (cd::moodName (settings.mood)).toLowerCase()
                      + " " + what[juce::jlimit (0, 3, content)];
    name = juce::File::createLegalFileName (name);
    auto out = folder == exportFolder() ? folder.getNonexistentChildFile (name, ".mid", false)
                                        : folder.getChildFile (name + ".mid");
    out.deleteFile();
    juce::FileOutputStream stream (out);
    if (stream.openedOk())
    {
        file.writeTo (stream, 1);
        stream.flush();
    }
    return out;
}

juce::File ChordDeckProcessor::tempMidiFile (int content)
{
    return writeMidiFile (content, juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("ChordDeck"));
}

juce::File ChordDeckProcessor::exportMidiFile (int content)
{
    return writeMidiFile (content, exportFolder());
}

//==============================================================================
void ChordDeckProcessor::prepareToPlay (double sr, int)
{
    sampleRate = sr > 0 ? sr : 44100.0;
    wasPlaying = false;
    keepBuffer.ensureSize (8192);
}

bool ChordDeckProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono())
        return false;
    return layouts.getMainInputChannelSet() == out;
}

void ChordDeckProcessor::allNotesOff (juce::MidiBuffer& midi, int offset)
{
    for (int ch = 0; ch < 16; ++ch)
        for (int p = 0; p < 128; ++p)
            if (activeNotes[(size_t) (ch * 128 + p)])
            {
                midi.addEvent (juce::MidiMessage::noteOff (ch + 1, p), offset);
                activeNotes[(size_t) (ch * 128 + p)] = 0;
            }
}

void ChordDeckProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    // Audio passes through untouched.
    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0) return;

    bool playing = false;
    double ppq = 0.0, bpm = 120.0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            playing = pos->getIsPlaying();
            if (auto p = pos->getPpqPosition()) ppq = *p; else playing = false;
            if (auto b = pos->getBpm()) bpm = *b;
        }
    bpm = juce::jlimit (20.0, 999.0, bpm);
    const double beatsPerSample = bpm / 60.0 / sampleRate;
    const double blockBeats = numSamples * beatsPerSample;

    const bool thru = param ("thru") > 0.5f;
    const bool enabled = param ("play") > 0.5f;
    const int chordCh = juce::jlimit (1, 16, (int) param ("chordch"));
    const int bassCh  = juce::jlimit (1, 16, (int) param ("bassch"));

    // ---- incoming MIDI: listen + thru ----
    if (! midi.isEmpty())
    {
        const bool recording = listening.load();
        auto& keep = keepBuffer;
        keep.clear();
        for (const auto meta : midi)
        {
            const auto m = meta.getMessage();
            if (recording && m.isNoteOnOrOff())
            {
                const double t = (playing ? ppq : listenClock) + meta.samplePosition * beatsPerSample;
                if (playing) listenUsedTransport = true;
                const int n = recCount.load();
                if (m.isNoteOn())
                {
                    if (n < maxRec)
                    {
                        rec[(size_t) n] = { t, -1.0, m.getNoteNumber(), m.getVelocity() };
                        recCount.store (n + 1);
                    }
                }
                else
                {
                    for (int i = n - 1; i >= 0; --i)
                        if (rec[(size_t) i].pitch == m.getNoteNumber() && rec[(size_t) i].length < 0)
                        {
                            rec[(size_t) i].length = std::max (0.05, t - rec[(size_t) i].start);
                            break;
                        }
                }
            }
            if (m.isNoteOnOrOff() && ! thru) continue;
            keep.addEvent (m, meta.samplePosition);
        }
        midi.swapWith (keep);
    }
    if (listening.load())
    {
        if (! playing) listenClock += blockBeats;
        if (listenUsedTransport && (! playing || (recCount.load() > 0 && ppq + 1.0e-3 < rec[0].start)))
            listenAutoStop.store (true);   // transport stopped or looped: one pass is enough
    }

    // ---- channel changes: release hanging notes ----
    if (chordCh != auditionChordCh || bassCh != auditionBassCh)
    {
        allNotesOff (midi, 0);
        auditionChordCh = chordCh;
        auditionBassCh = bassCh;
    }

    // ---- click-to-hear auditions ----
    const int aud = auditionSlot.exchange (-1);
    if (aud >= 0)
    {
        for (int code : auditionNotes)
        {
            const int ch = code >= 1000 ? bassCh : chordCh, p = code % 1000;
            midi.addEvent (juce::MidiMessage::noteOff (ch, p), 0);
        }
        auditionNotes.clear();
        const juce::SpinLock::ScopedTryLockType sl (playLock);
        if (sl.isLocked() && aud < (int) slotNotes.size())
        {
            for (int code : slotNotes[(size_t) aud])
            {
                if (auditionNotes.size() >= auditionNotes.capacity()) break;
                const int ch = code >= 1000 ? bassCh : chordCh, p = code % 1000;
                midi.addEvent (juce::MidiMessage::noteOn (ch, p, (juce::uint8) juce::jlimit (1, 127, (int) param ("velocity"))), 0);
                auditionNotes.push_back (code);
            }
            auditionSamplesLeft = (int) (sampleRate * 0.9);
            if (! playing) soundingSlot.store (aud);
        }
    }
    if (! auditionNotes.empty())
    {
        if (auditionSamplesLeft < numSamples)
        {
            for (int code : auditionNotes)
            {
                const int ch = code >= 1000 ? bassCh : chordCh, p = code % 1000;
                midi.addEvent (juce::MidiMessage::noteOff (ch, p), juce::jmax (0, auditionSamplesLeft));
            }
            auditionNotes.clear();
            if (! playing) soundingSlot.store (-1);
        }
        auditionSamplesLeft -= numSamples;
    }

    // ---- chords with the transport ----
    if (! playing || ! enabled)
    {
        if (wasPlaying)
        {
            allNotesOff (midi, 0);
            soundingSlot.store (-1);
        }
        wasPlaying = false;
        playPositionBeats.store (-1.0);
        return;
    }

    double pos0;
    if (wasPlaying && std::abs (ppq - expectedPos) < 0.05) pos0 = expectedPos;
    else
    {
        pos0 = ppq;
        allNotesOff (midi, 0);
    }
    expectedPos = pos0 + blockBeats;
    wasPlaying = true;

    const juce::SpinLock::ScopedTryLockType sl (playLock);
    if (! sl.isLocked()) return;

    const double loop = juce::jmax (1.0, playTotalBeats);
    const double inLoop = pos0 - std::floor (pos0 / loop) * loop;
    playPositionBeats.store (inLoop);
    soundingSlot.store (juce::jlimit (0, juce::jmax (0, (int) slotNotes.size() - 1), (int) std::floor (inLoop / playSlotBeats)));

    pending.clear();
    auto add = [&] (double beat, int type, int ev)
    {
        if (pending.size() >= pending.capacity()) return;
        const int o = juce::jlimit (0, numSamples - 1, (int) std::floor ((beat - pos0) / beatsPerSample));
        pending.push_back ({ o, type, ev });
    };
    for (int i = 0; i < (int) playEvents.size(); ++i)
    {
        const auto& e = playEvents[(size_t) i];
        double occ = std::ceil ((pos0 - e.start) / loop - 1.0e-9) * loop + e.start;
        if (occ < pos0 + blockBeats) add (occ, 1, i);
        const double off = e.start + e.length;
        occ = std::ceil ((pos0 - off) / loop - 1.0e-9) * loop + off;
        if (occ < pos0 + blockBeats) add (occ, 0, i);
    }
    std::sort (pending.begin(), pending.end(), [] (const Pending& a, const Pending& b)
    {
        return a.offset != b.offset ? a.offset < b.offset : a.type < b.type;   // offs before ons
    });

    for (auto& pe : pending)
    {
        const auto& e = playEvents[(size_t) pe.ev];
        const int ch = e.bass ? bassCh : chordCh;
        auto& act = activeNotes[(size_t) ((ch - 1) * 128 + e.pitch)];
        if (pe.type == 1)
        {
            if (act) midi.addEvent (juce::MidiMessage::noteOff (ch, e.pitch), pe.offset);
            midi.addEvent (juce::MidiMessage::noteOn (ch, e.pitch, (juce::uint8) e.vel), pe.offset);
            act = 1;
        }
        else if (act)
        {
            midi.addEvent (juce::MidiMessage::noteOff (ch, e.pitch), pe.offset);
            act = 0;
        }
    }
}

//==============================================================================
void ChordDeckProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::XmlElement root ("ChordDeckState");
    if (auto params = apvts.copyState().createXml())
        root.addChildElement (params.release());

    auto* data = root.createNewChildElement ("Data");
    data->setAttribute ("seed", seed);
    data->setAttribute ("editorW", editorW.load());
    data->setAttribute ("editorH", editorH.load());
    data->setAttribute ("progression", encodeProg (progression));
    juce::StringArray lk;
    for (auto& [slot, c] : locks) lk.add (juce::String (slot) + ":" + juce::String (c.root) + ":" + juce::String (c.quality));
    data->setAttribute ("locks", lk.joinIntoString (","));
    auto* mel = data->createNewChildElement ("Melody");
    mel->setAttribute ("length", melody.lengthBeats);
    mel->setAttribute ("source", melody.source);
    for (auto& n : melody.notes)
    {
        auto* x = mel->createNewChildElement ("N");
        x->setAttribute ("s", n.start);
        x->setAttribute ("l", n.length);
        x->setAttribute ("p", n.pitch);
        x->setAttribute ("v", n.vel);
    }
    copyXmlToBinary (root, destData);
}

void ChordDeckProcessor::setStateInformation (const void* bytes, int sizeInBytes)
{
    auto xml = getXmlFromBinary (bytes, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName ("ChordDeckState")) return;

    if (auto* params = xml->getChildByName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*params));

    if (auto* data = xml->getChildByName ("Data"))
    {
        seed = data->getIntAttribute ("seed", seed);
        editorW = juce::jlimit (700, 2400, data->getIntAttribute ("editorW", 1180));
        editorH = juce::jlimit (400, 1440, data->getIntAttribute ("editorH", 680));
        progression = decodeProg (data->getStringAttribute ("progression"));
        locks.clear();
        for (auto& t : juce::StringArray::fromTokens (data->getStringAttribute ("locks"), ",", ""))
        {
            auto p = juce::StringArray::fromTokens (t, ":", "");
            if (p.size() == 3) locks[p[0].getIntValue()] = { juce::jlimit (0, 11, p[1].getIntValue()), juce::jlimit (0, cd::numQualities - 1, p[2].getIntValue()) };
        }
        melody = {};
        if (auto* mel = data->getChildByName ("Melody"))
        {
            melody.lengthBeats = mel->getDoubleAttribute ("length");
            melody.source = mel->getStringAttribute ("source");
            for (auto* x : mel->getChildIterator())
                melody.notes.push_back ({ x->getDoubleAttribute ("s"), x->getDoubleAttribute ("l"),
                                          juce::jlimit (0, 127, x->getIntAttribute ("p")), juce::jlimit (1, 127, x->getIntAttribute ("v")) });
        }
        ++melodyVersion;
    }

    // keep the saved progression: only re-voice it
    history.clear();
    settings = readSettings();
    lastGenKey = { settings.tonic, settings.mode, settings.mood, settings.bars, settings.perBar, settings.fit, melodyVersion };
    rebuild();
}

juce::AudioProcessorEditor* ChordDeckProcessor::createEditor()
{
    return new ChordDeckEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ChordDeckProcessor();
}
