// Build: g++ -O2 -std=c++17 -ISource tests/render_test.cpp -o render_test && ./render_test
#include "DSP/AcidVoice.h"
#include "Sequencer.h"
#include <cstdio>
#include <cstdint>
#include <vector>
#include <memory>
#include <string>

using namespace avl;

static int failures = 0;
#define CHECK(c, msg) do { if (! (c)) { std::printf ("  FAIL: %s\n", msg); ++failures; } else std::printf ("  ok:   %s\n", msg); } while (0)

static void writeWav (const char* path, const std::vector<float>& d, int sr)
{
    FILE* f = std::fopen (path, "wb");
    const uint32_t n = (uint32_t) d.size(), bytes = n * 2, rate = (uint32_t) sr;
    const uint16_t fmt = 1, ch = 1, bits = 16, align = 2; const uint32_t br = rate * 2, sz = 16, riff = 36 + bytes;
    std::fwrite ("RIFF", 1, 4, f); std::fwrite (&riff, 4, 1, f); std::fwrite ("WAVEfmt ", 1, 8, f); std::fwrite (&sz, 4, 1, f);
    std::fwrite (&fmt, 2, 1, f); std::fwrite (&ch, 2, 1, f); std::fwrite (&rate, 4, 1, f); std::fwrite (&br, 4, 1, f);
    std::fwrite (&align, 2, 1, f); std::fwrite (&bits, 2, 1, f); std::fwrite ("data", 1, 4, f); std::fwrite (&bytes, 4, 1, f);
    for (float x : d) { const int16_t s = (int16_t) std::max (-32767.0f, std::min (32767.0f, x * 30000.0f)); std::fwrite (&s, 2, 1, f); }
    std::fclose (f);
}

struct Stats { float peak = 0, rms = 0; int nans = 0; };
static Stats stats (const std::vector<float>& d)
{
    Stats s; double acc = 0;
    for (float x : d) { if (! std::isfinite (x)) { ++s.nans; continue; } s.peak = std::max (s.peak, std::fabs (x)); acc += x * x; }
    s.rms = (float) std::sqrt (acc / std::max<size_t> (1, d.size()));
    return s;
}

static std::vector<float> render (Sequencer& seq, AcidVoice& v, double bpm, double seconds, int sr, std::vector<SeqEvent>* log = nullptr)
{
    const int block = 256; const double spq = sr * 60.0 / bpm;
    std::vector<float> out; double ppq = 0.0; seq.start (0.0);
    std::vector<SeqEvent> ev (256);
    const int total = (int) (seconds * sr);
    for (int pos = 0; pos < total; pos += block)
    {
        const double end = ppq + block / spq;
        const int n = seq.process (ppq, end, ev.data(), (int) ev.size());
        int ei = 0;
        for (int i = 0; i < block; ++i)
        {
            while (ei < n && (int) std::lround ((ev[ei].ppq - ppq) * spq) <= i)
            {
                const SeqEvent& e = ev[ei++]; if (log) log->push_back (e);
                if (e.type == SeqEvent::NoteOn) { v.setStepFilterOffset (e.filterOct); v.noteOn (e.note, e.accent, e.glide, e.glideMs, e.retrigger); }
                else if (e.type == SeqEvent::GateOff) v.gateOff();
                else v.triggerMod();
            }
            out.push_back (v.process());
        }
        ppq = end;
    }
    return out;
}

int main()
{
    const int sr = 44100;

    std::printf ("[1] sequencer semantics (note, slide, tie, rest, gate)\n");
    {
        auto song = std::make_unique<Song>();
        Pattern& p = song->patterns[0][0]; p.clear(); p.length = 8;
        auto set = [&] (int i, StepType t, int n, int sl = 0) { p.steps[i].type = t; p.steps[i].note = (uint8_t) n; p.steps[i].slide = (uint8_t) sl; };
        set (0, StepType::Note, 36, 1);   // slides into step 1
        set (1, StepType::Note, 43);      // glide target, then tie
        set (2, StepType::Tie, 0);
        set (3, StepType::Rest, 0);
        set (4, StepType::Note, 36);
        set (5, StepType::Rest, 0);
        set (6, StepType::Note, 48);
        set (7, StepType::Note, 41);
        Sequencer seq (song.get()); AcidVoice v; v.prepare (sr);
        std::vector<SeqEvent> log; render (seq, v, 120.0, 1.01, sr, &log);   // one 8-step cycle = 1.0 s at 120 BPM
        for (auto& e : log)
            std::printf ("    t=%.3f qn  %s step=%d note=%.0f glide=%d retrig=%d acc=%d\n", e.ppq,
                         e.type == SeqEvent::NoteOn ? "NOTE   " : e.type == SeqEvent::GateOff ? "GATEOFF" : "MOD    ", e.step, e.note, e.glide, e.retrigger, e.accent);
        int noteOns = 0, glides = 0, gateOffs = 0; double tieOff = -1;
        for (auto& e : log) { noteOns += e.type == SeqEvent::NoteOn; glides += (e.type == SeqEvent::NoteOn && e.glide); gateOffs += e.type == SeqEvent::GateOff; }
        for (auto& e : log) if (e.type == SeqEvent::GateOff && e.ppq > 0.45 && e.ppq < 0.8) tieOff = e.ppq;
        CHECK (noteOns >= 5, "5 note-ons per 8-step cycle");
        CHECK (glides == 1, "exactly one glide (step 0 slides into step 1, no retrigger)");
        CHECK (std::fabs (tieOff - 0.625) < 1e-6, "tie holds the gate: closes at 50% of tie step 2 (0.5 + 0.125 = 0.625 qn)");
    }

    std::printf ("[2] filter / voice stability\n");
    {
        bool allFinite = true; float worst = 0;
        for (float res : { 0.0f, 0.5f, 0.9f, 1.0f })
            for (float cut : { 0.0f, 0.3f, 0.7f, 1.0f })
            {
                AcidVoice v; v.prepare (sr); VoiceParams p; p.resonance = res; p.cutoff = cut; p.envMod = 1.0f; p.accent = 1.0f; p.volume = 1.0f; p.subLevel = 1.0f;
                v.setParams (p); v.noteOn (24, true, false, 100, true);
                for (int i = 0; i < sr; ++i) { const float y = v.process(); if (! std::isfinite (y)) allFinite = false; worst = std::max (worst, std::fabs (y)); }
            }
        CHECK (allFinite, "no NaN/Inf across resonance x cutoff grid (incl. res=1, env mod=1, accent=1)");
        CHECK (worst <= 1.001f, "output stays within +-1 (mixer clip)");
    }

    std::printf ("[3] filter response sanity\n");
    {
        // saw note, static filter (envMod 0): lower cutoff must reduce high-frequency energy
        auto hfEnergy = [&] (float cutoff) {
            AcidVoice v; v.prepare (sr); VoiceParams p; p.envMod = 0; p.cutoff = cutoff; p.resonance = 0.2f; p.vcaDecay = 1.0f; v.setParams (p);
            v.noteOn (48, false, false, 100, true);
            double e = 0, prev = 0; for (int i = 0; i < sr / 2; ++i) { const double y = v.process(); if (i > 2000) { const double d = y - prev; e += d * d; } prev = y; }
            return e; };
        CHECK (hfEnergy (0.2f) < 0.5 * hfEnergy (0.8f), "closing the cutoff reduces high-frequency content");
    }

    std::printf ("[4] demo render: 130 BPM, 4 bars of the demo pattern\n");
    {
        auto song = std::make_unique<Song>();
        Sequencer seq (song.get()); AcidVoice v; v.prepare (sr);
        VoiceParams p; p.cutoff = 0.28f; p.resonance = 0.78f; p.envMod = 0.72f; p.envDecay = 0.18f; p.accDecay = 0.0f; p.accent = 0.85f;
        p.vcaDecay = 0.75f; p.volume = 0.8f; p.subLevel = 0.0f; v.setParams (p);
        auto wav = render (seq, v, 130.0, 4 * 4 * 60.0 / 130.0 * 1.0, sr);
        const Stats s = stats (wav);
        std::printf ("    samples=%zu peak=%.3f rms=%.3f nans=%d\n", wav.size(), s.peak, s.rms, s.nans);
        CHECK (s.nans == 0 && s.peak > 0.2f && s.rms > 0.02f, "audible, finite output");
        writeWav ("demo_acid.wav", wav, sr);
    }

    std::printf ("[5] track mode: repeats + transpose\n");
    {
        auto song = std::make_unique<Song>();
        Track& t = song->tracks[0]; t.length = 2;
        t.steps[0].pattern = 0; t.steps[0].repeats = 2; t.steps[0].transpose = 0;
        t.steps[1].pattern = 0; t.steps[1].repeats = 1; t.steps[1].transpose = 7;
        Sequencer seq (song.get()); seq.cfg.mode = 2; seq.cfg.track = 0; AcidVoice v; v.prepare (sr);
        std::vector<SeqEvent> log; render (seq, v, 120.0, 3 * 16 * 0.125 + 0.2, sr, &log);   // 3 cycles of 16 sixteenths
        float firstNoteCycle[3] = { -1, -1, -1 }; int cyc = -1;
        for (auto& e : log) if (e.type == SeqEvent::NoteOn && e.step == 0) { ++cyc; if (cyc < 3) firstNoteCycle[cyc] = e.note; }
        std::printf ("    step-0 note per cycle: %.0f %.0f %.0f\n", firstNoteCycle[0], firstNoteCycle[1], firstNoteCycle[2]);
        CHECK (firstNoteCycle[0] == 36 && firstNoteCycle[1] == 36 && firstNoteCycle[2] == 43, "pattern repeats twice, then plays transposed +7");
    }

    std::printf (failures ? "\n%d FAILURE(S)\n" : "\nALL TESTS PASSED\n", failures);
    return failures ? 1 : 0;
}
