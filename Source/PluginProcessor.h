#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include "ChordEngine.h"
#include "ReaperBridge.h"

class ChordDeckProcessor : public juce::AudioProcessor,
                           public juce::VST3ClientExtensions,
                           private juce::AudioProcessorValueTreeState::Listener,
                           private juce::AsyncUpdater,
                           private juce::Timer
{
public:
    ChordDeckProcessor();
    ~ChordDeckProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::VST3ClientExtensions* getVST3ClientExtensions() override { return this; }
    void setIHostApplication (Steinberg::FUnknown* host) override { reaper.setHostContext (host); }
    bool isInReaper() const noexcept { return reaper.isReaper(); }

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    juce::AudioProcessorValueTreeState apvts;
    float param (const char* id) const { return apvts.getRawParameterValue (id)->load(); }
    void  setParam (const char* id, float plainValue);

    std::atomic<int> editorW { 1180 }, editorH { 680 };   // remembered window size

    //==========================================================================
    // Everything below is for the editor (message thread)
    const cd::Result&   getResult() const   { return result; }
    const cd::Melody&   getMelody() const   { return melody; }
    const cd::Settings& getSettings() const { return settings; }
    bool keyIsAuto() const  { return (int) param ("key") == 0; }
    bool modeIsAuto() const { return (int) param ("mode") == 0; }
    std::atomic<int> resultVersion { 0 };

    void newIdea();
    bool canGoBack() const { return ! history.empty(); }
    void goBack();
    void setChord (int slot, cd::Chord c);          // swap = lock that slot to this chord
    void toggleLock (int slot);
    std::vector<cd::Chord> alternatives (int slot, int count) const;
    juce::String chordName (const cd::Chord& c) const;

    void clearMelody();
    void startListening();
    void stopListening();
    bool isListening() const { return listening.load(); }
    int  recordedCount() const { return recCount.load(); }
    bool loadMidiFile (const juce::File& f, juce::String& error);
    bool importFromReaper (juce::String& error);

    void audition (int slot) { auditionSlot.store (slot); }
    std::atomic<int> soundingSlot { -1 };           // slot playing right now (for the GUI)

    enum DragContent { dragChordsBass, dragChords, dragBass, dragAll, numDragContents };
    juce::File writeMidiFile (int content, const juce::File& folder);
    juce::File tempMidiFile (int content);
    juce::File exportMidiFile (int content);
    static juce::File exportFolder();

    std::atomic<double> playPositionBeats { -1.0 };

    static constexpr int maxRec = 2048;

private:
    void parameterChanged (const juce::String& id, float) override;
    void handleAsyncUpdate() override;
    void timerCallback() override;
    void rebuild();
    void pushHistory();
    cd::Settings readSettings();
    void setMelody (const cd::Melody& m);
    void allNotesOff (juce::MidiBuffer& midi, int offset);

    ReaperBridge reaper;

    // message-thread state
    cd::Engine engine;
    cd::Melody melody;
    cd::Settings settings;
    cd::Result result;
    int seed = 1;
    int melodyVersion = 0;
    std::vector<cd::Chord> progression;
    std::map<int, cd::Chord> locks;
    struct HistoryItem { int seed; std::vector<cd::Chord> progression; std::map<int, cd::Chord> locks; };
    std::vector<HistoryItem> history;
    struct GenKey
    {
        int tonic = -1, mode = -1, mood = -1, bars = -1, perBar = -1, fit = -1, melody = -1;
        bool operator== (const GenKey& o) const
        {
            return tonic == o.tonic && mode == o.mode && mood == o.mood && bars == o.bars && perBar == o.perBar && fit == o.fit && melody == o.melody;
        }
    };
    GenKey lastGenKey;
    bool forceGenerate = false;

    // shared with the audio thread
    juce::SpinLock playLock;
    std::vector<cd::Event> playEvents;
    std::vector<std::vector<int>> slotNotes;   // voicing + bass per slot, for auditions
    double playTotalBeats = 32.0, playSlotBeats = 4.0;

    // listening (audio thread writes)
    struct RecNote { double start; double length; int pitch; int vel; };
    std::array<RecNote, maxRec> rec {};
    std::atomic<int> recCount { 0 };
    std::atomic<bool> listening { false }, listenAutoStop { false };
    bool listenUsedTransport = false;
    double listenClock = 0.0;

    // audio thread
    double sampleRate = 44100.0;
    bool wasPlaying = false;
    double expectedPos = 0.0;
    std::atomic<int> auditionSlot { -1 };
    int auditionSamplesLeft = 0;
    std::vector<int> auditionNotes;
    int auditionChordCh = 1, auditionBassCh = 1;
    std::array<juce::uint8, 16 * 128> activeNotes {};
    struct Pending { int offset; int type; int ev; };
    std::vector<Pending> pending;
    juce::MidiBuffer keepBuffer;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChordDeckProcessor)
};
