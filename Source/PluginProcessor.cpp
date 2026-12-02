#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <array>
#include <cstring>

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout AcidForgeProcessor::createLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> v;
    auto pid = [] (const char* id) { return juce::ParameterID { id, 1 }; };
    auto f = [&] (const char* id, const char* name, float lo, float hi, float def)
    { v.push_back (std::make_unique<juce::AudioParameterFloat> (pid (id), name, juce::NormalisableRange<float> (lo, hi), def)); };
    auto c = [&] (const char* id, const char* name, juce::StringArray items, int def)
    { v.push_back (std::make_unique<juce::AudioParameterChoice> (pid (id), name, items, def)); };
    auto b = [&] (const char* id, const char* name, bool def)
    { v.push_back (std::make_unique<juce::AudioParameterBool> (pid (id), name, def)); };

    // --- oscillator
    f ("tune", "Tune (cents)", -500.0f, 500.0f, 0.0f);
    c ("mainWave", "Main Wave", { "Saw", "Square", "Off" }, 0);
    c ("subWave",  "Sub Wave",  { "Saw", "Triangle", "Square" }, 1);
    c ("subOct",   "Sub Octave", { "-1", "-2" }, 0);
    f ("sub", "Sub", 0.0f, 1.0f, 0.0f);
    // --- filter
    f ("cutoff", "Cutoff", 0.0f, 1.0f, 0.35f);
    f ("res", "Resonance", 0.0f, 1.0f, 0.6f);
    f ("tracking", "Tracking", 0.0f, 1.0f, 0.0f);
    f ("envMod", "Env Mod", 0.0f, 1.0f, 0.65f);
    f ("envDecay", "Env Decay", 0.0f, 1.0f, 0.2f);
    f ("accDecay", "Acc Decay", 0.0f, 1.0f, 0.0f);
    f ("accent", "Accent", 0.0f, 1.0f, 0.6f);
    // --- amp / mod env / output
    f ("vcaDecay", "VCA Decay", 0.0f, 1.0f, 0.75f);
    f ("modAtt", "Mod Attack", 0.0f, 1.0f, 0.3f);
    f ("modDec", "Mod Decay", 0.0f, 1.0f, 0.5f);
    f ("modVcf", "VCF Depth", -1.0f, 1.0f, 0.0f);
    f ("modVca", "VCA Depth", -1.0f, 1.0f, 0.0f);
    f ("volume", "Volume", 0.0f, 1.0f, 0.7f);
    b ("fullRange", "Full Range (FR)", false);
    b ("extCutoff", "Extended Cutoff", true);
    // --- sequencer
    c ("seqMode", "Sequencer", { "Off (MIDI play)", "Pattern", "Track" }, 1);
    juce::StringArray banks, pats, tracks { "I", "II", "III", "IV", "V", "VI", "VII" };
    for (int i = 1; i <= 7; ++i)  banks.add (juce::String (i));
    for (int i = 1; i <= 8; ++i)  pats.add ("A" + juce::String (i));
    for (int i = 1; i <= 8; ++i)  pats.add ("B" + juce::String (i));
    c ("bank", "Pattern Bank", banks, 0);
    c ("patt", "Pattern", pats, 0);
    c ("track", "Track", tracks, 0);
    f ("tempo", "Tempo (standalone)", 40.0f, 300.0f, 128.0f);
    b ("run", "Run (standalone)", false);
    b ("rtAcc", "RT Accent", false);
    b ("rtSld", "RT Slide", false);
    b ("rtEnv", "RT Mod Env", false);
    b ("rtMute", "RT Mute", false);
    return { v.begin(), v.end() };
}

//==============================================================================
AcidForgeProcessor::AcidForgeProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "ACIDFORGE", createLayout()),
      song (new avl::Song()),
      seq (song.get())
{
}

int AcidForgeProcessor::currentBank() const         { return juce::jlimit (0, 6,  (int) raw ("bank")); }
int AcidForgeProcessor::currentPatternIndex() const { return juce::jlimit (0, 15, (int) raw ("patt")); }

void AcidForgeProcessor::prepareToPlay (double sr, int)
{
    sampleRate = sr;
    voice.prepare (sr);
    seq.stop();
    heldCount = 0;
    internalPpq = expectedPpq = 0.0;
}

bool AcidForgeProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        || l.getMainOutputChannelSet() == juce::AudioChannelSet::mono();
}

//==============================================================================
namespace
{
    enum CmdType : uint8_t { kNoteOn, kGateOff, kMod, kCcOffset, kStepOffset };
    struct Cmd { int sample = 0; CmdType type = kNoteOn; bool accent = false, glide = false, retrig = true;
                 float note = 36.0f, glideMs = 100.0f, value = 0.0f; };
}

void AcidForgeProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    buffer.clear();

    // ---- parameters -> voice
    avl::VoiceParams vp;
    vp.tuneCents = raw ("tune");
    vp.mainWave = (int) raw ("mainWave");  vp.subWave = (int) raw ("subWave");  vp.subOctDown = 1 + (int) raw ("subOct");
    vp.subLevel = raw ("sub");
    vp.cutoff = raw ("cutoff"); vp.resonance = raw ("res"); vp.tracking = raw ("tracking");
    vp.envMod = raw ("envMod"); vp.envDecay = raw ("envDecay"); vp.accDecay = raw ("accDecay"); vp.accent = raw ("accent");
    vp.vcaDecay = raw ("vcaDecay");
    vp.modAttack = raw ("modAtt"); vp.modDecay = raw ("modDec"); vp.modVcf = raw ("modVcf"); vp.modVca = raw ("modVca");
    vp.volume = raw ("volume");
    vp.fullRange = raw ("fullRange") > 0.5f; vp.extendedCutoff = raw ("extCutoff") > 0.5f;
    voice.setParams (vp);

    // ---- transport (host if it reports a PPQ position, otherwise the internal standalone clock)
    double bpm = 120.0, ppq = 0.0;
    bool hasHost = false, playing = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto b = pos->getBpm()) bpm = *b;
            if (auto p = pos->getPpqPosition()) { hasHost = true; ppq = *p; }
            playing = pos->getIsPlaying();
        }
    if (! hasHost) { bpm = raw ("tempo"); playing = raw ("run") > 0.5f; ppq = internalPpq; }
    bpm = juce::jmax (20.0, bpm);
    const double samplesPerQN = sampleRate * 60.0 / bpm;

    // ---- sequencer configuration
    const int mode = (int) raw ("seqMode");                  // 0 off, 1 pattern, 2 track
    seq.cfg.mode = (mode == 2) ? 2 : 1;
    seq.cfg.bank = currentBank();  seq.cfg.pattern = currentPatternIndex();
    seq.cfg.track = juce::jlimit (0, 6, (int) raw ("track"));
    seq.cfg.rtAccent = raw ("rtAcc") > 0.5f;  seq.cfg.rtSlide = raw ("rtSld") > 0.5f;
    seq.cfg.rtEnv = raw ("rtEnv") > 0.5f;     seq.cfg.rtMute = raw ("rtMute") > 0.5f;

    std::array<Cmd, 512> cmds;
    int numCmds = 0;
    auto add = [&] (const Cmd& c) { if (numCmds < (int) cmds.size()) cmds[(size_t) numCmds++] = c; };
    auto gateOffAt = [&] (int s) { Cmd c; c.sample = s; c.type = kGateOff; add (c); };

    const bool wantSeq = mode != 0 && playing;
    if (wantSeq && (! seq.isRunning() || mode != lastMode || std::abs (ppq - expectedPpq) > 0.05))
    {
        if (seq.isRunning()) gateOffAt (0);
        seq.start (ppq);
        heldCount = 0;
    }
    if (! wantSeq && seq.isRunning()) { seq.stop(); gateOffAt (0); }
    lastMode = mode;
    const bool seqRunning = seq.isRunning();

    // ---- MIDI input
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        const int s = juce::jlimit (0, juce::jmax (0, n - 1), meta.samplePosition);

        if (m.isNoteOn())
        {
            const int note = m.getNoteNumber();
            if (note == 0) { Cmd c; c.sample = s; c.type = kMod; add (c); continue; }     // MIDI note 0 = mod env trigger
            if (seqRunning) { seq.cfg.rtTranspose = juce::jlimit (-24, 24, note - 36); continue; }   // C2 = no transpose

            if (heldCount < 16) held[heldCount++] = note;
            const bool legato = heldCount > 1;
            Cmd c; c.sample = s; c.type = kNoteOn; c.note = (float) note; c.accent = m.getVelocity() >= 64;
            c.glide = legato; c.retrig = ! legato; add (c);
        }
        else if (m.isNoteOff())
        {
            if (seqRunning) continue;
            const int note = m.getNoteNumber();
            for (int i = 0; i < heldCount; ++i)
                if (held[i] == note) { for (int j = i; j < heldCount - 1; ++j) held[j] = held[j + 1]; --heldCount; break; }
            if (heldCount == 0) gateOffAt (s);
            else { Cmd c; c.sample = s; c.type = kNoteOn; c.note = (float) held[heldCount - 1]; c.glide = true; c.retrig = false; add (c); }
        }
        else if (m.isController())
        {
            const int cc = m.getControllerNumber(), val = m.getControllerValue();
            if (cc == 74)      { Cmd c; c.sample = s; c.type = kCcOffset; c.value = (val - 78) * 4.0f / 112.0f; add (c); }
            else if (cc == 80) { const bool on = val >= 64; if (on && ! modCcOn) { Cmd c; c.sample = s; c.type = kMod; add (c); } modCcOn = on; }
        }
        if (m.isAllNotesOff() || m.isAllSoundOff()) { heldCount = 0; gateOffAt (s); }
    }

    // ---- sequencer events -> sample-accurate commands
    if (seqRunning)
    {
        std::array<avl::SeqEvent, 128> ev;
        const int ne = seq.process (ppq, ppq + n / samplesPerQN, ev.data(), (int) ev.size());
        for (int i = 0; i < ne; ++i)
        {
            const auto& e = ev[(size_t) i];
            Cmd c; c.sample = juce::jlimit (0, juce::jmax (0, n - 1), (int) std::lround ((e.ppq - ppq) * samplesPerQN));
            if (e.type == avl::SeqEvent::NoteOn)
            { c.type = kNoteOn; c.note = e.note; c.accent = e.accent; c.glide = e.glide; c.retrig = e.retrigger; c.glideMs = e.glideMs; c.value = e.filterOct; }
            else if (e.type == avl::SeqEvent::GateOff) c.type = kGateOff;
            else c.type = kMod;
            if (e.type == avl::SeqEvent::NoteOn)    // per-step filter CV offset, applied just before the note
            { Cmd o; o.sample = c.sample; o.type = kStepOffset; o.value = e.filterOct; add (o); }
            add (c);
        }
    }

    // stable insertion sort by sample position (tiny array, no allocation)
    for (int i = 1; i < numCmds; ++i)
    {
        const Cmd c = cmds[(size_t) i]; int j = i - 1;
        while (j >= 0 && cmds[(size_t) j].sample > c.sample) { cmds[(size_t) (j + 1)] = cmds[(size_t) j]; --j; }
        cmds[(size_t) (j + 1)] = c;
    }

    // ---- render
    float* l = buffer.getWritePointer (0);
    float* r = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    int ci = 0;
    for (int i = 0; i < n; ++i)
    {
        while (ci < numCmds && cmds[(size_t) ci].sample <= i)
        {
            const Cmd& c = cmds[(size_t) ci++];
            switch (c.type)
            {
                case kNoteOn:   voice.noteOn (c.note, c.accent, c.glide, c.glideMs, c.retrig); break;
                case kGateOff:  voice.gateOff(); break;
                case kMod:      voice.triggerMod(); break;
                case kCcOffset:   voice.setCcFilterOffset (c.value);   break;   // MIDI CC#74
                case kStepOffset: voice.setStepFilterOffset (c.value); break;   // per-step filter CV
            }
        }
        const float y = voice.process();
        l[i] = y;
        if (r != nullptr) r[i] = y;
    }

    // ---- advance internal clock
    const double advance = n / samplesPerQN;
    if (! hasHost) internalPpq = playing ? internalPpq + advance : 0.0;
    expectedPpq = ppq + advance;
}

//==============================================================================
void AcidForgeProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    if (auto xml = state.createXml())
    {
        xml->setAttribute ("song", juce::Base64::toBase64 (song.get(), sizeof (avl::Song)));
        copyXmlToBinary (*xml, dest);
    }
}

void AcidForgeProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
        {
            juce::MemoryOutputStream mo;
            if (juce::Base64::convertFromBase64 (mo, xml->getStringAttribute ("song"))
                && mo.getDataSize() == sizeof (avl::Song))
                std::memcpy (song.get(), mo.getData(), sizeof (avl::Song));
            xml->removeAttribute ("song");
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
        }
}

juce::AudioProcessorEditor* AcidForgeProcessor::createEditor() { return new AcidForgeEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new AcidForgeProcessor(); }
