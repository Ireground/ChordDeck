#include "ReaperBridge.h"
#include <pluginterfaces/base/funknown.h>

namespace
{
    // Layout from REAPER SDK's reaper_vst3_interfaces.h (REAPER 5.02+)
    class IReaperHostApplication : public Steinberg::FUnknown
    {
    public:
        virtual void* PLUGIN_API getReaperApi (Steinberg::CStringA funcname) = 0;
        virtual void* PLUGIN_API getReaperParent (Steinberg::uint32 w) = 0; // 1 track, 2 take, 3 project
        virtual void* PLUGIN_API reaperExtended (Steinberg::uint32 call, void* p1, void* p2, void* p3) = 0;
    };

    const Steinberg::TUID reaperHostIID = INLINE_UID (0x79655E36, 0x77EE4267, 0xA573FEF7, 0x4912C27C);

    IReaperHostApplication* asReaper (void* p) { return static_cast<IReaperHostApplication*> (p); }
}

ReaperBridge::~ReaperBridge()
{
    if (host != nullptr)
        asReaper (host)->release();
}

void ReaperBridge::setHostContext (Steinberg::FUnknown* hostContext)
{
    if (hostContext == nullptr || host != nullptr)
        return;

    void* obj = nullptr;
    if (hostContext->queryInterface (reaperHostIID, &obj) == Steinberg::kResultOk && obj != nullptr)
        host = obj;   // keep the reference; released in destructor
}

bool ReaperBridge::getMelodyItem (cd::Melody& out, juce::String& error) const
{
    if (host == nullptr) { error = "NOT REAPER"; return false; }
    auto* h = asReaper (host);

    using GetSelItemFn  = void* (*) (void* proj, int idx);
    using PtrFn         = void* (*) (void*);
    using BoolFn        = bool (*) (void*);
    using InfoFn        = double (*) (void* obj, const char* name);
    using CountEvtsFn   = int (*) (void* take, int* notes, int* ccs, int* syx);
    using GetNoteFn     = bool (*) (void* take, int idx, bool* sel, bool* muted, double* sppq, double* eppq, int* chan, int* pitch, int* vel);
    using PpqToQnFn     = double (*) (void* take, double ppq);
    using TimeToQnFn    = double (*) (void* proj, double t);
    using CountItemsFn  = int (*) (void* track);
    using GetTrackItemFn= void* (*) (void* track, int idx);
    using TakeNameFn    = const char* (*) (void* take);

    auto getSel     = reinterpret_cast<GetSelItemFn>   (h->getReaperApi ("GetSelectedMediaItem"));
    auto activeTake = reinterpret_cast<PtrFn>          (h->getReaperApi ("GetActiveTake"));
    auto isMidi     = reinterpret_cast<BoolFn>         (h->getReaperApi ("TakeIsMIDI"));
    auto itemInfo   = reinterpret_cast<InfoFn>         (h->getReaperApi ("GetMediaItemInfo_Value"));
    auto countEvts  = reinterpret_cast<CountEvtsFn>    (h->getReaperApi ("MIDI_CountEvts"));
    auto getNote    = reinterpret_cast<GetNoteFn>      (h->getReaperApi ("MIDI_GetNote"));
    auto ppqToQn    = reinterpret_cast<PpqToQnFn>      (h->getReaperApi ("MIDI_GetProjQNFromPPQPos"));
    auto timeToQn   = reinterpret_cast<TimeToQnFn>     (h->getReaperApi ("TimeMap2_timeToQN"));
    auto countItems = reinterpret_cast<CountItemsFn>   (h->getReaperApi ("CountTrackMediaItems"));
    auto trackItem  = reinterpret_cast<GetTrackItemFn> (h->getReaperApi ("GetTrackMediaItem"));
    auto takeName   = reinterpret_cast<TakeNameFn>     (h->getReaperApi ("GetTakeName"));

    if (getSel == nullptr || activeTake == nullptr || isMidi == nullptr || itemInfo == nullptr || countEvts == nullptr
        || getNote == nullptr || ppqToQn == nullptr || timeToQn == nullptr)
    {
        error = "OLD REAPER";
        return false;
    }

    void* proj = h->getReaperParent (3);
    auto midiTakeOf = [&] (void* item) -> void*
    {
        if (item == nullptr) return nullptr;
        void* t = activeTake (item);
        return (t != nullptr && isMidi (t)) ? t : nullptr;
    };

    void* item = getSel (proj, 0);
    void* take = midiTakeOf (item);
    if (take == nullptr && countItems != nullptr && trackItem != nullptr)
    {
        // nothing (MIDI) selected: use the first MIDI item on this plugin's track
        if (void* track = h->getReaperParent (1))
            for (int i = 0, n = countItems (track); i < n && take == nullptr; ++i)
            {
                item = trackItem (track, i);
                take = midiTakeOf (item);
            }
    }
    if (take == nullptr) { error = "NO MIDI ITEM"; return false; }

    const double pos = itemInfo (item, "D_POSITION");
    const double len = itemInfo (item, "D_LENGTH");
    const double qStart = timeToQn (proj, pos), qEnd = timeToQn (proj, pos + len);

    int numNotes = 0, ccs = 0, syx = 0;
    countEvts (take, &numNotes, &ccs, &syx);

    cd::Melody m;
    for (int i = 0; i < numNotes; ++i)
    {
        bool sel = false, muted = false;
        double s = 0, e = 0;
        int ch = 0, pitch = 0, vel = 0;
        if (! getNote (take, i, &sel, &muted, &s, &e, &ch, &pitch, &vel) || muted) continue;
        const double qs = ppqToQn (take, s), qe = ppqToQn (take, e);
        if (qs >= qEnd - 1.0e-6 || qe <= qStart) continue;
        cd::Note n;
        n.start = std::max (0.0, qs - qStart);
        n.length = std::max (0.05, std::min (qe, qEnd) - std::max (qs, qStart));
        n.pitch = pitch;
        n.vel = vel;
        m.notes.push_back (n);
    }
    if (m.notes.empty()) { error = "EMPTY ITEM"; return false; }

    m.lengthBeats = qEnd - qStart;
    const char* nm = takeName != nullptr ? takeName (take) : nullptr;
    m.source = nm != nullptr && *nm != 0 ? juce::String::fromUTF8 (nm) : juce::String ("REAPER item");
    out = m;
    return true;
}
