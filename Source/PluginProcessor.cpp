#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

namespace
{
template <size_t N>
juce::StringArray makeChoiceArray (const std::array<const char*, N>& items)
{
    juce::StringArray arr;
    for (const auto* item : items)
        arr.add (item);
    return arr;
}
} // namespace

VocalChordAudioProcessor::VocalChordAudioProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    regenerateArrangement (false);
}

VocalChordAudioProcessor::~VocalChordAudioProcessor() = default;

juce::AudioProcessorValueTreeState::ParameterLayout VocalChordAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    juce::StringArray scaleNames;
    for (const auto& s : VocalAI::kScales)
        scaleNames.add (s.name);

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("root", 1), "Root Key (Sa)", makeChoiceArray (VocalAI::kRootNames), 0));

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("scale", 1), "Scale / Raga", scaleNames, 0));

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("bars", 1), "Length", juce::StringArray { "Full Vocal", "4 Bars", "8 Bars", "16 Bars", "32 Bars" }, 0));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("bpm", 1), "BPM",
        juce::NormalisableRange<float> (50.0f, 200.0f, 1.0f), 90.0f));

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("style", 1), "Style", makeChoiceArray (VocalAI::kStyleNames), 0));

    params.push_back (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID ("humanize", 1), "Human Touch (%)", 0, 100, 55));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("strumMs", 1), "Chord Strum (ms)",
        juce::NormalisableRange<float> (0.0f, 80.0f, 1.0f), 22.0f));

    params.push_back (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID ("melody", 1), "Counter Melody (%)", 0, 100, 65));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("previewGain", 1), "Preview Vol",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.70f));

    return { params.begin(), params.end() };
}

const juce::String VocalChordAudioProcessor::getName() const { return JucePlugin_Name; }
bool VocalChordAudioProcessor::acceptsMidi() const { return true; }
bool VocalChordAudioProcessor::producesMidi() const { return true; }
bool VocalChordAudioProcessor::isMidiEffect() const { return false; }
double VocalChordAudioProcessor::getTailLengthSeconds() const { return 0.2; }
int VocalChordAudioProcessor::getNumPrograms() { return 1; }
int VocalChordAudioProcessor::getCurrentProgram() { return 0; }
void VocalChordAudioProcessor::setCurrentProgram (int) {}
const juce::String VocalChordAudioProcessor::getProgramName (int) { return {}; }
void VocalChordAudioProcessor::changeProgramName (int, const juce::String&) {}
bool VocalChordAudioProcessor::hasEditor() const { return true; }

void VocalChordAudioProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    releaseAllSynthNotes();
}

void VocalChordAudioProcessor::releaseResources()
{
    releaseAllSynthNotes();
}

bool VocalChordAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto outSet = layouts.getMainOutputChannelSet();
    return outSet == juce::AudioChannelSet::stereo() || outSet == juce::AudioChannelSet::mono();
}

void VocalChordAudioProcessor::loadAndAnalyzeVocal (const juce::File& file)
{
    auto analyzed = analyzer.analyzeFile (file);

    {
        const juce::ScopedLock sl (dataLock);
        currentAnalysis = analyzed;
    }

    if (analyzed.valid)
    {
        if (auto* rootParam = apvts.getParameter ("root"))
            rootParam->setValueNotifyingHost (rootParam->convertTo0to1 (static_cast<float> (analyzed.detectedRootPc)));

        if (auto* scaleParam = apvts.getParameter ("scale"))
            scaleParam->setValueNotifyingHost (scaleParam->convertTo0to1 (static_cast<float> (analyzed.detectedScaleIndex)));

        if (auto* bpmParam = apvts.getParameter ("bpm"))
        {
            const float clampedBpm = std::clamp (static_cast<float> (std::round (analyzed.detectedBpm)), 50.0f, 200.0f);
            bpmParam->setValueNotifyingHost (bpmParam->convertTo0to1 (clampedBpm));
        }
    }

    variationSeed.store (0, std::memory_order_relaxed);
    regenerateArrangement (false);

    if (analyzed.valid)
    {
        resetPlayheadRequested.store (true, std::memory_order_relaxed);
        previewPlaying.store (true, std::memory_order_relaxed);
    }
}

void VocalChordAudioProcessor::regenerateArrangement (bool bumpSeed)
{
    if (bumpSeed)
        variationSeed.fetch_add (1, std::memory_order_relaxed);

    const int rootPc     = static_cast<int> (apvts.getRawParameterValue ("root")->load());
    const int scaleIdx   = static_cast<int> (apvts.getRawParameterValue ("scale")->load());
    const int barsChoice = static_cast<int> (apvts.getRawParameterValue ("bars")->load());
    const int styleIdx   = static_cast<int> (apvts.getRawParameterValue ("style")->load());
    const double bpm     = static_cast<double> (apvts.getRawParameterValue ("bpm")->load());
    const float humanize = apvts.getRawParameterValue ("humanize")->load() * 0.01f;
    const float strumMs  = apvts.getRawParameterValue ("strumMs")->load();
    const float melody   = apvts.getRawParameterValue ("melody")->load() * 0.01f;
    const int seed       = variationSeed.load (std::memory_order_relaxed);

    const juce::ScopedLock sl (dataLock);

    int numBars = 8;
    if (barsChoice == 0) // Full Vocal
    {
        if (currentAnalysis.valid && currentAnalysis.durationSeconds > 1.0)
        {
            const double exactBars = (currentAnalysis.durationSeconds * bpm) / 240.0;
            numBars = static_cast<int> (std::ceil (exactBars / 4.0) * 4.0);
            numBars = std::clamp (numBars, 4, 128);
        }
        else
        {
            numBars = 8;
        }
    }
    else if (barsChoice == 1) numBars = 4;
    else if (barsChoice == 2) numBars = 8;
    else if (barsChoice == 3) numBars = 16;
    else if (barsChoice == 4) numBars = 32;

    currentArrangement = VocalAI::ChordMelodyEngine::generate (
        currentAnalysis, rootPc, scaleIdx, bpm, numBars, styleIdx,
        humanize, strumMs, melody, seed);
}

juce::File VocalChordAudioProcessor::prepareTempMidiFile()
{
    const auto dragDir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                             .getChildFile ("VocalChordAI_Drag");
    dragDir.createDirectory();

    // Clean up older temp MIDI files to prevent clutter
    for (const auto& oldFile : dragDir.findChildFiles (juce::File::findFiles, false, "*.mid"))
        oldFile.deleteFile();

    const auto stamp = juce::String (juce::Time::getMillisecondCounter());
    const auto outFile = dragDir.getChildFile ("VocalChordAI_" + stamp + ".mid");

    const juce::ScopedLock sl (dataLock);
    const bool includeMelody = (currentArrangement.styleIndex != 1);
    VocalAI::ChordMelodyEngine::writeMidiFile (currentArrangement, outFile, true, includeMelody);
    return outFile;
}

bool VocalChordAudioProcessor::exportMidiToFile (const juce::File& destFile)
{
    const juce::ScopedLock sl (dataLock);
    const bool includeMelody = (currentArrangement.styleIndex != 1);
    return VocalAI::ChordMelodyEngine::writeMidiFile (currentArrangement, destFile, true, includeMelody);
}

void VocalChordAudioProcessor::togglePreviewPlayback() noexcept
{
    const bool next = !previewPlaying.load (std::memory_order_relaxed);
    if (next)
        resetPlayheadRequested.store (true, std::memory_order_relaxed);
    previewPlaying.store (next, std::memory_order_relaxed);
}

void VocalChordAudioProcessor::triggerSynthNote (int midiNote, int channel, int velocity) noexcept
{
    const double hz = 440.0 * std::pow (2.0, (static_cast<double> (midiNote) - 69.0) / 12.0);
    const double inc = hz / currentSampleRate;

    // Reuse existing voice on same note/channel or find free slot
    int slot = -1;
    for (int i = 0; i < static_cast<int> (voices.size()); ++i)
    {
        if (voices[static_cast<size_t> (i)].active
            && voices[static_cast<size_t> (i)].midiNote == midiNote
            && voices[static_cast<size_t> (i)].channel == channel)
        {
            slot = i;
            break;
        }
        if (!voices[static_cast<size_t> (i)].active && slot < 0)
            slot = i;
    }
    if (slot < 0)
        slot = 0;

    auto& v = voices[static_cast<size_t> (slot)];
    v.active = true;
    v.midiNote = midiNote;
    v.channel = channel;
    v.phase = 0.0;
    v.phaseInc = inc;
    v.velocity = static_cast<float> (velocity) / 127.0f;
    v.env = 0.02f;
    v.releasing = false;
}

void VocalChordAudioProcessor::releaseSynthNote (int midiNote, int channel) noexcept
{
    for (auto& v : voices)
    {
        if (v.active && v.midiNote == midiNote && v.channel == channel)
            v.releasing = true;
    }
}

void VocalChordAudioProcessor::releaseAllSynthNotes() noexcept
{
    for (auto& v : voices)
        v.releasing = true;
}

void VocalChordAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                             juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    const int numSamples = buffer.getNumSamples();
    const float previewGain = apvts.getRawParameterValue ("previewGain")->load();

    // Incoming MIDI notes can also audition the built-in synth
    for (const auto meta : midiMessages)
    {
        const auto msg = meta.getMessage();
        if (msg.isNoteOn (false))
            triggerSynthNote (msg.getNoteNumber(), msg.getChannel(), msg.getVelocity());
        else if (msg.isNoteOff (true))
            releaseSynthNote (msg.getNoteNumber(), msg.getChannel());
    }

    if (resetPlayheadRequested.exchange (false, std::memory_order_relaxed))
    {
        playheadBeat = 0.0;
        releaseAllSynthNotes();
    }

    if (previewPlaying.load (std::memory_order_relaxed))
    {
        const juce::ScopedTryLock sl (dataLock);
        if (sl.isLocked() && !currentArrangement.notes.empty())
        {
            const double totalBeats = static_cast<double> (currentArrangement.numBars) * 4.0;
            const double beatsPerSample = (currentArrangement.bpm / 60.0) / currentSampleRate;
            const double blockStartBeat = playheadBeat;
            const double blockEndBeat = blockStartBeat + beatsPerSample * numSamples;

            for (const auto& n : currentArrangement.notes)
            {
                const double noteEnd = n.startBeats + n.durationBeats;
                if (n.startBeats >= blockStartBeat && n.startBeats < blockEndBeat)
                {
                    const int samplePos = juce::jlimit (0, std::max (0, numSamples - 1),
                                                        static_cast<int> ((n.startBeats - blockStartBeat) / beatsPerSample));
                    triggerSynthNote (n.midiNote, n.channel, n.velocity);
                    midiMessages.addEvent (juce::MidiMessage::noteOn (n.channel, n.midiNote, static_cast<juce::uint8> (n.velocity)), samplePos);
                }
                if (noteEnd >= blockStartBeat && noteEnd < blockEndBeat)
                {
                    const int samplePos = juce::jlimit (0, std::max (0, numSamples - 1),
                                                        static_cast<int> ((noteEnd - blockStartBeat) / beatsPerSample));
                    releaseSynthNote (n.midiNote, n.channel);
                    midiMessages.addEvent (juce::MidiMessage::noteOff (n.channel, n.midiNote), samplePos);
                }
            }

            playheadBeat = blockEndBeat;
            if (playheadBeat >= totalBeats)
            {
                playheadBeat = std::fmod (playheadBeat, totalBeats);
                releaseAllSynthNotes();
            }
            playheadBeatAtomic.store (playheadBeat, std::memory_order_relaxed);
        }
    }
    else
    {
        if (playheadBeat > 0.0)
        {
            playheadBeat = 0.0;
            playheadBeatAtomic.store (0.0, std::memory_order_relaxed);
            releaseAllSynthNotes();
        }
    }

    // Render lightweight warm electric-piano/pad + lead synth for instant preview
    if (previewGain > 0.001f && buffer.getNumChannels() > 0)
    {
        float* left = buffer.getWritePointer (0);
        float* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
        constexpr double twoPi = 6.283185307179586;

        for (int s = 0; s < numSamples; ++s)
        {
            float mixL = 0.0f;
            float mixR = 0.0f;

            for (auto& v : voices)
            {
                if (!v.active)
                    continue;

                if (v.releasing)
                {
                    v.env *= 0.9985f;
                    if (v.env < 0.0005f)
                    {
                        v.active = false;
                        continue;
                    }
                }
                else
                {
                    v.env += (1.0f - v.env) * 0.004f;
                }

                const float fund = static_cast<float> (std::sin (v.phase * twoPi));
                const float harm2 = static_cast<float> (std::sin (v.phase * twoPi * 2.0));
                const float harm3 = static_cast<float> (std::sin (v.phase * twoPi * 3.0));

                float sample = 0.0f;
                if (v.channel == 1)
                {
                    // Warm electric piano / pad timbre for chords
                    sample = (fund * 0.72f + harm2 * 0.20f + harm3 * 0.08f) * v.env * v.velocity * 0.14f;
                    mixL += sample * 0.92f;
                    mixR += sample * 1.08f;
                }
                else
                {
                    // Expressive bell/flute timbre for counter-melody
                    sample = (fund * 0.80f + harm2 * 0.15f + harm3 * 0.05f) * v.env * v.velocity * 0.17f;
                    mixL += sample * 1.06f;
                    mixR += sample * 0.94f;
                }

                v.phase += v.phaseInc;
                if (v.phase >= 1.0)
                    v.phase -= 1.0;
            }

            left[s] += std::tanh (mixL * previewGain);
            if (right != nullptr)
                right[s] += std::tanh (mixR * previewGain);
        }
    }
}

juce::AudioProcessorEditor* VocalChordAudioProcessor::createEditor()
{
    return new VocalChordAudioProcessorEditor (*this);
}

void VocalChordAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void VocalChordAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState (getXmlFromBinary (data, sizeInBytes));
    if (xmlState != nullptr && xmlState->hasTagName (apvts.state.getType()))
    {
        apvts.replaceState (juce::ValueTree::fromXml (*xmlState));
        regenerateArrangement (false);
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new VocalChordAudioProcessor();
}
