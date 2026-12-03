// Click detector. Build: g++ -O2 -std=c++17 -ISource tests/click_test.cpp -o click_test && ./click_test
// A "click" = a sample-to-sample discontinuity: large second difference |y[n]-2y[n-1]+y[n-2]|
// right after a sequencer event. Smooth bass content has small second differences.
#include "DSP/AcidVoice.h"
#include "Sequencer.h"
#include <cstdio>
#include <vector>
#include <memory>
using namespace avl;

struct Result { float maxD2 = 0; int clicks = 0; int events = 0; };

static Result run (Pattern pat, VoiceParams vp, double bpm, int bars, float thr)
{
    const int sr = 44100, block = 128; const double spq = sr * 60.0 / bpm;
    auto song = std::make_unique<Song>(); song->patterns[0][0] = pat;
    Sequencer seq (song.get()); AcidVoice v; v.prepare (sr); v.setParams (vp);
    seq.start (0.0);
    std::vector<float> y; std::vector<int> evSamples; double ppq = 0; std::vector<SeqEvent> ev (256);
    const int total = (int) (bars * 4 * 60.0 / bpm * sr);
    for (int pos = 0; pos < total; pos += block)
    {
        const double end = ppq + block / spq; const int n = seq.process (ppq, end, ev.data(), 256); int ei = 0;
        for (int i = 0; i < block; ++i)
        {
            while (ei < n && (int) std::lround ((ev[ei].ppq - ppq) * spq) <= i)
            {
                const SeqEvent& e = ev[ei++]; evSamples.push_back ((int) y.size());
                if (e.type == SeqEvent::NoteOn) { v.setStepFilterOffset (e.filterOct); v.noteOn (e.note, e.accent, e.glide, e.glideMs, e.retrigger); }
                else if (e.type == SeqEvent::GateOff) v.gateOff(); else v.triggerMod();
            }
            y.push_back (v.process());
        }
        ppq = end;
    }
    Result r; r.events = (int) evSamples.size();
    for (int e : evSamples)
        for (int i = std::max (2, e); i < std::min ((int) y.size(), e + 48); ++i)
        {
            const float d2 = std::fabs (y[i] - 2 * y[i - 1] + y[i - 2]);
            r.maxD2 = std::max (r.maxD2, d2);
            if (d2 > thr) ++r.clicks;
        }
    return r;
}

int main()
{
    const float thr = 0.12f;
    std::printf ("%-44s %8s %8s %8s\n", "scenario", "events", "maxD2", "clicks>0.12");
    int totalClicks = 0;
    struct Sc { const char* name; float res, cut, envMod, accent; bool allAccent, allSlide, gate; int seed; };
    const Sc sc[] = {
        { "demo-like, accents+slides, res 0.78",      0.78f, 0.28f, 0.72f, 0.85f, false, false, false, 1 },
        { "ALL steps accent+slide, res 0.5",           0.5f,  0.4f,  0.8f,  1.0f,  true,  true,  false, 2 },
        { "ALL steps accent+slide, res 0.95, env 1.0", 0.95f, 0.3f,  1.0f,  1.0f,  true,  true,  false, 3 },
        { "random pattern, accent only, res 0.7",      0.7f,  0.35f, 0.9f,  1.0f,  true,  false, false, 4 },
        { "random pattern, slide only, res 0.7",       0.7f,  0.35f, 0.9f,  0.6f,  false, true,  false, 5 },
    };
    for (const auto& s : sc)
    {
        Pattern p; p.randomize ((uint32_t) (s.seed * 7919));
        for (int i = 0; i < 16; ++i)
        {
            if (p.steps[i].type == StepType::Tie) p.steps[i].type = StepType::Note;
            p.steps[i].accent = s.allAccent ? 1 : p.steps[i].accent; p.steps[i].slide = s.allSlide ? 1 : p.steps[i].slide;
            p.steps[i].filterCv = (int8_t) ((i % 4) * 6 - 6);     // vary the per-step filter offset too
        }
        p.length = 16;
        VoiceParams vp; vp.resonance = s.res; vp.cutoff = s.cut; vp.envMod = s.envMod; vp.accent = s.accent; vp.volume = 0.8f; vp.accDecay = 0.1f; vp.envDecay = 0.3f;
        const Result r = run (p, vp, 130.0, 8, thr);
        totalClicks += r.clicks;
        std::printf ("%-44s %8d %8.3f %8d\n", s.name, r.events, r.maxD2, r.clicks);
    }
    std::printf ("\nTOTAL click samples: %d  -> %s\n", totalClicks, totalClicks == 0 ? "CLEAN" : "CLICKS PRESENT");
    return totalClicks == 0 ? 0 : 1;
}
