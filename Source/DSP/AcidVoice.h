#pragma once
// AcidForge voice: a TB-303-style monosynth voice with extras (sub osc, modulation envelope).
// Pure C++17, no JUCE dependency, so it can be unit-tested offline.
//
// Control-voltage model (taken from the behaviour described in the public Avalon manual, App. B):
//  * The filter CV has a resting value of 3.28 V; everything is expressed as an offset from it.
//  * ENV MOD is referenced to that resting voltage, so a deeper envelope also decays *below* rest.
//  * The modulation envelope has a progressive static offset (see modVoltsVcf / modGainVca).
// All "volts -> octaves" scalings below are tunable by ear (kOctPerVolt etc.).

#include <algorithm>
#include <cmath>

namespace avl
{
constexpr float kPi         = 3.14159265358979323846f;
constexpr float kRestVolts  = 3.28f;
constexpr float kOctPerVolt = 0.55f;   // internal CV scaling, tune by ear

inline float fastTanh (float x) noexcept
{
    x = std::max (-3.0f, std::min (3.0f, x));
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

inline float polyBlep (float t, float dt) noexcept
{
    if (t < dt)         { t /= dt;           return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt)  { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

struct VoiceParams
{
    float tuneCents = 0.0f;
    int   mainWave = 0;          // 0 saw, 1 square, 2 off
    int   subWave = 1;           // 0 saw, 1 triangle, 2 square
    int   subOctDown = 1;        // 1 or 2 octaves below
    float subLevel = 0.0f;       // 0..1
    float cutoff = 0.45f, resonance = 0.5f, tracking = 0.0f;           // 0..1
    float envMod = 0.6f, envDecay = 0.25f, accDecay = 0.0f, accent = 0.6f;  // 0..1
    float vcaDecay = 0.75f;      // 0 = envelope off, 1 = 4 s (0.75 = 3 s, like a 303)
    float modAttack = 0.3f, modDecay = 0.5f;                            // 0..1 (exp mapped)
    float modVcf = 0.0f, modVca = 0.0f;                                 // -1..+1
    float volume = 0.7f;
    bool  fullRange = false;     // false: -6 dB @ 70 Hz, true: -6 dB @ 30 Hz
    bool  extendedCutoff = true; // extended low end of the cutoff range
};

// 4-pole zero-delay-feedback ladder, semi-implicit nonlinearity (tanh in the feedback loop).
// Output is tapped after the 3rd stage -> ~18 dB/oct slope like the TB-303 diode ladder.
// NOTE: this is an approximation of the diode ladder, not a component-level model.
class DiodeLadder
{
public:
    void reset() noexcept { z[0] = z[1] = z[2] = z[3] = 0.0f; }

    float process (float x, float G, float k) noexcept
    {
        const float G2 = G * G, G4 = G2 * G2, a = 1.0f - G;
        const float S  = G2 * G * a * z[0] + G2 * a * z[1] + G * a * z[2] + a * z[3];
        const float y4 = (G4 * x + S) / (1.0f + k * G4);      // linear ZDF solution of the loop
        float in = fastTanh (x - k * y4);                      // saturate the loop input
        float tap = 0.0f;
        for (int i = 0; i < 4; ++i)
        {
            const float v = (in - z[i]) * G;
            const float y = v + z[i];
            z[i] = y + v;
            in = y;
            if (i == 2) tap = y;
        }
        return tap;
    }

private:
    float z[4] { 0, 0, 0, 0 };
};

class AcidVoice
{
public:
    void prepare (double sampleRate) noexcept
    {
        sr = (float) sampleRate;
        smoothCoef = 1.0f - std::exp (-1.0f / (0.005f * sr));
        vcaAttInc  = 1.0f / (0.003f * sr);
        vcaRelCoef = std::exp (-1.0f / (0.008f * sr));
        fenvAtkCoef = 1.0f - std::exp (-1.0f / (0.0007f * sr));   // ~0.7 ms: fast, but never a hard step
        accentCoef  = 1.0f - std::exp (-1.0f / (0.004f * sr));    // accent on/off crossfade ~4 ms
        offsetCoef  = 1.0f - std::exp (-1.0f / (0.003f * sr));    // step / CC filter offsets ~3 ms
        outCoef     = 1.0f - std::exp (-1.0f / (0.0012f * sr));   // final VCA gain de-zipper
        reset();
        setParams (p);
    }

    void reset() noexcept
    {
        ladder.reset();
        mainPhase = subPhase = 0.0f;
        fenv = sweep = modEnv = vcaLevel = 0.0f;
        fenvAtk = false; accentMix = 0.0f; stepOffS = ccOffS = 0.0f; vcaS = 0.0f;
        modStage = 0; gate = false; accentActive = false;
        curNote = targetNote = 36.0f; glideCoef = 1.0f;
        hpState = 0.0f;
        cutoffS = p.cutoff; resS = p.resonance; subS = p.subLevel; volS = p.volume;
    }

    void setParams (const VoiceParams& np) noexcept
    {
        p = np;
        const float f6 = p.fullRange ? 30.0f : 70.0f;
        hpCoef = 1.0f - std::exp (-2.0f * kPi * (f6 * 1.7320508f) / sr);   // 1st order: -6 dB @ f6

        vcaOff = p.vcaDecay < 0.01f;
        const float vcaTime = std::max (0.02f, 4.0f * p.vcaDecay);
        vcaDecCoef = std::exp (-1.0f / ((vcaTime / 3.0f) * sr));

        const float att = 0.0009f * std::pow (6.0f / 0.0009f, p.modAttack);
        const float dec = 0.0017f * std::pow (10.0f / 0.0017f, p.modDecay);
        modAttInc  = 1.0f / (att * sr);
        modDecCoef = std::exp (-1.0f / ((dec / 3.0f) * sr));
        updateFilterEnvCoef();
    }

    // glide=true: slide into the note without retriggering (TB-303 slide / MIDI legato)
    void noteOn (float midiNote, bool accent, bool glide, float glideMs, bool retrigger) noexcept
    {
        targetNote = midiNote;
        if (glide)
            glideCoef = 1.0f - std::exp (-1.0f / (std::max (1.0f, glideMs) * 0.001f * sr / 3.0f));
        else { curNote = midiNote; glideCoef = 1.0f; }

        accentActive = accent;
        updateFilterEnvCoef();
        if (retrigger)
        {
            fenvAtk = true;         // filter envelope rises quickly instead of jumping
            vcaStage = 0;           // attack
        }
        gate = true;
    }

    void gateOff() noexcept { gate = false; }
    void triggerMod() noexcept { modStage = 1; }
    void setStepFilterOffset (float oct) noexcept { stepOff = oct; }
    void setCcFilterOffset (float oct) noexcept   { ccOff = oct; }

    float process() noexcept
    {
        cutoffS += (p.cutoff - cutoffS) * smoothCoef;
        resS    += (p.resonance - resS) * smoothCoef;
        subS    += (p.subLevel - subS) * smoothCoef;
        volS    += (p.volume - volS) * smoothCoef;

        // ---- pitch / oscillators
        curNote += (targetNote - curNote) * glideCoef;
        const float freq = 440.0f * std::exp2 ((curNote - 69.0f) / 12.0f + p.tuneCents / 1200.0f);
        const float dt = std::min (freq / sr, 0.45f);

        mainPhase += dt; if (mainPhase >= 1.0f) mainPhase -= 1.0f;
        float osc = 0.0f;
        if (p.mainWave == 0)
            osc += 2.0f * mainPhase - 1.0f - polyBlep (mainPhase, dt);
        else if (p.mainWave == 1)
            osc += square (mainPhase, dt);

        if (subS > 0.001f)
        {
            const float sdt = dt * (p.subOctDown >= 2 ? 0.25f : 0.5f);
            subPhase += sdt; if (subPhase >= 1.0f) subPhase -= 1.0f;
            float s;
            if (p.subWave == 0)      s = 2.0f * subPhase - 1.0f - polyBlep (subPhase, sdt);
            else if (p.subWave == 1) s = 4.0f * std::fabs (subPhase - 0.5f) - 1.0f;
            else                     s = square (subPhase, sdt);
            osc += subS * s;
        }

        // ---- envelopes
        if (fenvAtk) { fenv += (1.0f - fenv) * fenvAtkCoef; if (fenv > 0.995f) { fenv = 1.0f; fenvAtk = false; } }
        else         fenv *= fenvCoef;

        accentMix += ((accentActive ? 1.0f : 0.0f) - accentMix) * accentCoef;   // never switches abruptly
        stepOffS  += (stepOff - stepOffS) * offsetCoef;
        ccOffS    += (ccOff   - ccOffS)   * offsetCoef;

        const float sweepTarget = accentMix * fenv;
        const float slewTau = 0.008f + 0.045f * resS;        // more resonance -> more slew
        sweep += (sweepTarget - sweep) * (1.0f - std::exp (-1.0f / (slewTau * sr)));

        if (modStage == 1)      { modEnv += modAttInc; if (modEnv >= 1.0f) { modEnv = 1.0f; modStage = 2; } }
        else if (modStage == 2) { modEnv *= modDecCoef; if (modEnv < 1e-5f) { modEnv = 0.0f; modStage = 0; } }

        if (gate)
        {
            if (vcaStage == 0) { vcaLevel += vcaAttInc; if (vcaLevel >= 1.0f) { vcaLevel = 1.0f; vcaStage = 1; } }
            else               vcaLevel *= vcaDecCoef;
        }
        else vcaLevel *= vcaRelCoef;

        // ---- filter control voltage -> cutoff
        const float lo = p.extendedCutoff ? 30.0f : 120.0f, hi = 5000.0f;
        const float restHz = lo * std::pow (hi / lo, cutoffS);

        const float vEnv = p.envMod * (10.0f * fenv - kRestVolts);
        const float vAcc = p.accent * 3.0f * sweep;
        const float vMod = p.modVcf * (6.3f * modEnv - 3.0f);

        const float xo = (curNote - 39.0f) / 12.0f;            // D#2 is the tracking changeover key
        const float trackOct = p.tracking * (xo >= 0.0f ? 0.5f * xo
                                                        : xo * (0.6f + 0.2f * std::min (-xo, 2.0f)));

        const float oct = kOctPerVolt * (vEnv + vAcc + vMod) + trackOct + stepOffS + ccOffS;
        float fc = restHz * std::exp2 (std::max (-8.0f, std::min (8.0f, oct)));
        fc = std::max (8.0f, std::min (fc, std::min (0.45f * sr, 18000.0f)));

        const float g = std::tan (kPi * fc / sr);
        const float G = g / (1.0f + g);
        const float k = 4.0f * resS;
        float y = ladder.process (osc * 0.8f, G, k) * (1.0f + 0.5f * k);

        // ---- VCA: envelope (+accent boost) plus modulation envelope
        float vca = 0.0f;
        if (! vcaOff)
        {
            const float boost = 1.0f + 0.8f * p.accent * fenv * accentMix;
            vca = vcaLevel * boost;
        }
        const float d = p.modVca;
        vca += (d >= 0.0f) ? d * modEnv : -d * (1.0f - modEnv);   // negative depth = open drone that closes on trigger
        vcaS += (std::max (0.0f, std::min (vca, 2.0f)) - vcaS) * outCoef;
        y *= vcaS;

        // ---- output: HPF, volume, asymmetric "mixer" clip
        hpState += hpCoef * (y - hpState);
        y -= hpState;
        y *= volS * 1.2f;
        return 0.9f * (fastTanh (y + 0.10f) - fastTanh (0.10f));   // asymmetric clip, bounded by +-1
    }

private:
    static float square (float ph, float dt) noexcept
    {
        float s = ph < 0.5f ? 1.0f : -1.0f;
        s += polyBlep (ph, dt);
        float t2 = ph + 0.5f; if (t2 >= 1.0f) t2 -= 1.0f;
        return s - polyBlep (t2, dt);
    }

    void updateFilterEnvCoef() noexcept
    {
        const float knob = accentActive ? p.accDecay : p.envDecay;
        const float time = 0.2f + 1.8f * knob;                 // 200 ms .. 2 s
        fenvCoef = std::exp (-1.0f / ((time / 3.0f) * sr));
    }

    VoiceParams p;
    DiodeLadder ladder;
    float sr = 44100.0f, smoothCoef = 0.01f;
    float mainPhase = 0, subPhase = 0;
    float curNote = 36, targetNote = 36, glideCoef = 1;
    float fenv = 0, fenvCoef = 0.999f, sweep = 0;
    float modEnv = 0, modAttInc = 0.001f, modDecCoef = 0.999f; int modStage = 0;
    float vcaLevel = 0, vcaAttInc = 0.01f, vcaDecCoef = 0.9999f, vcaRelCoef = 0.99f; int vcaStage = 0; bool vcaOff = false;
    float hpState = 0, hpCoef = 0.01f;
    float cutoffS = 0.5f, resS = 0.5f, subS = 0, volS = 0.7f;
    float stepOff = 0, ccOff = 0, stepOffS = 0, ccOffS = 0;
    float fenvAtkCoef = 0.05f, accentCoef = 0.01f, offsetCoef = 0.01f, outCoef = 0.05f;
    float accentMix = 0, vcaS = 0;
    bool  fenvAtk = false;
    bool gate = false, accentActive = false;
};
} // namespace avl
