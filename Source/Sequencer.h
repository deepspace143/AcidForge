#pragma once
// Step sequencer: 64-step patterns, 7 banks x 16 patterns, 7 tracks x 64 track steps.
// Pure C++17 (no JUCE). Time is expressed in quarter notes (host PPQ).

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace avl
{
enum class StepType : uint8_t { Rest = 0, Note = 1, Tie = 2 };

struct Step
{
    StepType type = StepType::Rest;
    uint8_t  note = 36;          // MIDI note (36 = 65.4 Hz, the 303's default C)
    uint8_t  slideIdx = 1;       // 0..3 -> 30 / 100 / 250 / 1000 ms
    uint8_t  gateIdx = 2;        // 0..3 -> 10 / 30 / 50 / 90 %
    int8_t   filterCv = 0;       // -64..+48 (112 values over 4 octaves)
    uint8_t  accent = 0, slide = 0, modEnv = 0, active = 1;
};

inline double gateFraction (int idx)  { static const double t[4] { 0.10, 0.30, 0.50, 0.90 }; return t[std::max (0, std::min (3, idx))]; }
inline float  slideTimeMs (int idx)   { static const float  t[4] { 30.f, 100.f, 250.f, 1000.f }; return t[std::max (0, std::min (3, idx))]; }
// 0..3: 1/32, 1/16, 1/8, 1/4;  4..7: the same as triplets
inline double stepLengthQN (int ts)
{
    static const double t[8] { 0.125, 0.25, 0.5, 1.0, 0.125 * 2 / 3, 0.25 * 2 / 3, 0.5 * 2 / 3, 2.0 / 3 };
    return t[std::max (0, std::min (7, ts))];
}

struct Pattern
{
    Step    steps[64];
    int32_t length = 16;         // last step (1..64)
    int32_t timeSig = 1;         // see stepLengthQN
    int32_t shuffle = 0;         // 0..7
    int32_t direction = 0;       // 0 fwd, 1 rev, 2 pendulum, 3 random
    int32_t transpose = 0;       // semitones

    void clear() { *this = Pattern(); }

    void rotate (int amount)
    {
        const int len = std::max (1, std::min (64, (int) length));
        Step tmp[64];
        for (int i = 0; i < len; ++i) tmp[((i + amount) % len + len) % len] = steps[i];
        for (int i = 0; i < len; ++i) steps[i] = tmp[i];
    }

    void randomize (uint32_t seed)
    {
        static const int scale[8] { 0, 0, 3, 5, 7, 10, 12, 15 };
        auto next = [&seed] { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; };
        for (int i = 0; i < 64; ++i)
        {
            Step s;
            const uint32_t r = next() % 100;
            s.type   = r < 60 ? StepType::Note : (r < 72 ? StepType::Tie : StepType::Rest);
            s.note   = (uint8_t) (36 + scale[next() % 8] + ((next() % 4) == 0 ? 12 : 0));
            s.accent = (next() % 4) == 0;
            s.slide  = (next() % 5) == 0;
            steps[i] = s;
        }
    }

    void loadDemo()
    {
        struct D { StepType t; int n; int a; int s; };
        const D d[16] = {
            { StepType::Note, 36, 0, 0 }, { StepType::Note, 36, 0, 0 }, { StepType::Note, 48, 1, 0 }, { StepType::Rest, 36, 0, 0 },
            { StepType::Note, 36, 0, 1 }, { StepType::Note, 39, 0, 0 }, { StepType::Rest, 36, 0, 0 }, { StepType::Note, 36, 0, 0 },
            { StepType::Note, 43, 1, 1 }, { StepType::Note, 41, 0, 0 }, { StepType::Note, 36, 0, 0 }, { StepType::Rest, 36, 0, 0 },
            { StepType::Note, 36, 0, 0 }, { StepType::Note, 48, 0, 1 }, { StepType::Note, 46, 1, 0 }, { StepType::Note, 43, 0, 0 } };
        for (int i = 0; i < 16; ++i)
        {
            steps[i].type = d[i].t; steps[i].note = (uint8_t) d[i].n;
            steps[i].accent = (uint8_t) d[i].a; steps[i].slide = (uint8_t) d[i].s;
        }
    }
};

struct TrackStep { uint8_t pattern = 0; int8_t transpose = 0; uint8_t repeats = 1; };
struct Track     { TrackStep steps[64]; int32_t length = 64; };

struct Song
{
    Pattern patterns[7][16];
    Track   tracks[7];
    Song() { patterns[0][0].loadDemo(); }
};
static_assert (std::is_trivially_copyable<Song>::value, "Song is serialised as raw bytes");

struct SeqEvent
{
    enum Type : uint8_t { NoteOn, GateOff, ModTrig };
    Type   type = NoteOn;
    double ppq = 0.0;
    float  note = 36.0f, glideMs = 100.0f, filterOct = 0.0f;
    bool   accent = false, glide = false, retrigger = true;
    int    step = 0;
};

class Sequencer
{
public:
    struct Config
    {
        int  mode = 1;                  // 1 = pattern, 2 = track
        int  bank = 0, pattern = 0;     // selected pattern (0..6, 0..15)
        int  track = 0;                 // selected track (0..6)
        int  chainFirst = -1, chainLast = -1;
        int  rtTranspose = 0;           // realtime transpose in semitones
        bool rtAccent = false, rtSlide = false, rtEnv = false, rtMute = false;
    } cfg;

    std::atomic<int> uiStep { -1 };

    explicit Sequencer (Song* s) : song (s) {}

    bool isRunning() const { return running; }

    void start (double ppq)
    {
        running = true;
        trackStep = 0; repeatsDone = 0; trackTranspose = 0;
        gateOpen = false; gateOffPpq = -1.0; prevSlide = false; prevSlideMs = 100.0f; lastGateIdx = 2;

        if (cfg.mode == 2)
        {
            playBank = std::max (0, std::min (6, cfg.track));
            const Track& tr = song->tracks[playBank];
            playPat = tr.steps[0].pattern & 15; trackTranspose = tr.steps[0].transpose;
        }
        else
        {
            playBank = std::max (0, std::min (6, cfg.bank));
            playPat  = (cfg.chainFirst >= 0 && cfg.chainLast >= cfg.chainFirst) ? cfg.chainFirst : (cfg.pattern & 15);
        }
        pat = &song->patterns[playBank][playPat];

        const double len = stepLengthQN (pat->timeSig);
        gridPpq   = std::ceil (ppq / len - 1e-6) * len;
        gridIndex = (int64_t) std::llround (gridPpq / len);
        counter   = (cfg.mode == 1) ? (int) (gridIndex % cycleLen (*pat)) : 0;   // bar-aligned in pattern mode
        uiStep = -1;
    }

    void stop() { running = false; gateOpen = false; uiStep = -1; }

    // Generates the events that fall inside [ppqStart, ppqEnd).
    int process (double /*ppqStart*/, double ppqEnd, SeqEvent* out, int maxOut)
    {
        int n = 0;
        while (running && n < maxOut - 4)
        {
            const double evT = gridPpq + shuffleOffset();
            const double gT  = (gateOpen && gateOffPpq >= 0.0) ? gateOffPpq : 1e300;
            const double t   = std::min (evT, gT);
            if (t >= ppqEnd) break;

            if (gT <= evT)
            {
                SeqEvent e; e.type = SeqEvent::GateOff; e.ppq = gT; out[n++] = e;
                gateOpen = false; gateOffPpq = -1.0; prevSlide = false;
            }
            else
                fireStep (evT, out, n);
        }
        return n;
    }

private:
    int cycleLen (const Pattern& p) const
    {
        const int len = std::max (1, std::min (64, (int) p.length));
        return p.direction == 2 ? 2 * len : len;
    }

    int indexFor (const Pattern& p, int c)
    {
        const int len = std::max (1, std::min (64, (int) p.length));
        switch (p.direction)
        {
            case 1:  return len - 1 - (c % len);
            case 2:  { const int m = c % (2 * len); return m < len ? m : 2 * len - 1 - m; }
            case 3:  return (int) (nextRand() % (uint32_t) len);
            default: return c % len;
        }
    }

    uint32_t nextRand() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

    double shuffleOffset() const
    {
        if (! pat || pat->timeSig >= 4 || (gridIndex & 1) == 0) return 0.0;
        return pat->shuffle * 0.05 * stepLengthQN (pat->timeSig);
    }

    void onCycleEnd()
    {
        if (cfg.mode == 2)
        {
            const Track& tr = song->tracks[playBank];
            if (++repeatsDone >= std::max (1, (int) tr.steps[trackStep].repeats))
            {
                repeatsDone = 0;
                trackStep = (trackStep + 1) % std::max (1, std::min (64, (int) tr.length));
            }
            playPat = tr.steps[trackStep].pattern & 15;
            trackTranspose = tr.steps[trackStep].transpose;
        }
        else
        {
            const bool chain = cfg.chainFirst >= 0 && cfg.chainLast >= cfg.chainFirst;
            if (chain && playBank == cfg.bank && playPat >= cfg.chainFirst && playPat <= cfg.chainLast)
                playPat = (playPat + 1 > cfg.chainLast) ? cfg.chainFirst : playPat + 1;
            else
            {
                playBank = std::max (0, std::min (6, cfg.bank));
                playPat  = chain ? cfg.chainFirst : (cfg.pattern & 15);
            }
        }
        pat = &song->patterns[playBank][playPat];
    }

    int advanceToActive()
    {
        for (int guard = 0; guard < 256; ++guard)
        {
            if (counter >= cycleLen (*pat)) { onCycleEnd(); counter = 0; }
            const int idx = indexFor (*pat, counter);
            if (pat->steps[idx].active) return idx;
            ++counter;
        }
        return indexFor (*pat, counter);
    }

    bool peekNextIsTie() const
    {
        if (pat->direction == 3) return false;
        const int cl  = cycleLen (*pat);
        const int len = std::max (1, std::min (64, (int) pat->length));
        for (int c = counter; c < cl; ++c)
        {
            int idx;
            if (pat->direction == 1)      idx = len - 1 - (c % len);
            else if (pat->direction == 2) { const int m = c % (2 * len); idx = m < len ? m : 2 * len - 1 - m; }
            else                          idx = c % len;
            if (pat->steps[idx].active) return pat->steps[idx].type == StepType::Tie && ! cfg.rtMute;
        }
        return false;
    }

    void fireStep (double evPpq, SeqEvent* out, int& n)
    {
        const int idx = advanceToActive();
        const Step& s = pat->steps[idx];
        ++counter;
        uiStep = idx;

        const double len = stepLengthQN (pat->timeSig);
        const bool accent = s.accent || cfg.rtAccent;
        const bool slide  = s.slide  || cfg.rtSlide;
        const bool env    = s.modEnv || cfg.rtEnv;
        StepType type = cfg.rtMute ? StepType::Rest : s.type;
        if (type == StepType::Tie && ! gateOpen) type = StepType::Rest;

        if (env) { SeqEvent e; e.type = SeqEvent::ModTrig; e.ppq = evPpq; e.step = idx; out[n++] = e; }

        if (type == StepType::Note)
        {
            SeqEvent e; e.type = SeqEvent::NoteOn; e.ppq = evPpq; e.step = idx;
            e.note = (float) std::max (0, std::min (127, s.note + pat->transpose + trackTranspose + cfg.rtTranspose));
            e.accent = accent;
            e.glide = prevSlide && gateOpen;
            e.retrigger = ! e.glide;
            e.glideMs = prevSlideMs;
            e.filterOct = s.filterCv * 4.0f / 112.0f;
            out[n++] = e;
            gateOpen = true;
            lastGateIdx = s.gateIdx;
            gateOffPpq = (slide || peekNextIsTie()) ? -1.0 : evPpq + gateFraction (s.gateIdx) * len;
            prevSlide = slide; prevSlideMs = slideTimeMs (s.slideIdx);
        }
        else if (type == StepType::Tie)
        {
            gateOffPpq = peekNextIsTie() ? -1.0 : evPpq + gateFraction (lastGateIdx) * len;
            prevSlide = false;
        }
        else   // rest
        {
            if (gateOpen) { SeqEvent e; e.type = SeqEvent::GateOff; e.ppq = evPpq; out[n++] = e; }
            gateOpen = false; gateOffPpq = -1.0; prevSlide = false;
        }

        gridPpq += len;
        ++gridIndex;
    }

    Song* song;
    Pattern* pat = nullptr;
    bool running = false, gateOpen = false, prevSlide = false;
    double gridPpq = 0.0, gateOffPpq = -1.0;
    int64_t gridIndex = 0;
    int counter = 0, playBank = 0, playPat = 0, trackStep = 0, repeatsDone = 0, trackTranspose = 0, lastGateIdx = 2;
    float prevSlideMs = 100.0f;
    uint32_t rng = 0x12345678u;
};
} // namespace avl
