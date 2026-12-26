#include "PluginProcessor.h"
#include "PluginEditor.h"

SwarArrangerAudioProcessor::SwarArrangerAudioProcessor()
    : AudioProcessor(BusesProperties()
                     .withInput("Input", juce::AudioChannelSet::stereo(), true)
                     .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "PARAMS", createParameterLayout())
{
    arrangement = engine.buildArrangement(110.0, 0, 110.0, swar::Genre::Romantic, 4, 4, swar::PianoStyle::GenrePattern);
}

juce::AudioProcessorValueTreeState::ParameterLayout SwarArrangerAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        "bpmMode", "BPM Mode",
        juce::StringArray{ "FL Host Sync", "Auto Vocal BPM", "Manual BPM" }, 0));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        "manualBpm", "Manual BPM",
        juce::NormalisableRange<float>(60.0f, 180.0f, 1.0f), 110.0f));

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        "genre", "Genre",
        juce::StringArray{ "Auto Detect", "Dance / Item Song", "Romantic Ballad", "Sad / Dard", "Desi Folk" }, 0));

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        "pianoStyle", "Piano Style",
        juce::StringArray{ "Genre Pattern", "Basic Block Chords", "Basic 2-Beat Chords" }, 0));

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        "preIntro", "Pre-Intro Bars",
        juce::StringArray{ "0 Bars", "4 Bars", "8 Bars" }, 1));

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        "outroBars", "Outro Bars",
        juce::StringArray{ "4 Bars", "8 Bars" }, 0));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        "pianoVol", "Indian Piano Vol", 0.0f, 1.0f, 0.85f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        "bassVol", "Bass Vol", 0.0f, 1.0f, 0.75f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        "padVol", "Strings/Pad Vol", 0.0f, 1.0f, 0.55f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        "hookVol", "Intro/Mid Hook Vol", 0.0f, 1.0f, 0.75f));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        "muteMusic", "Mute Music Preview", false));

    return { p.begin(), p.end() };
}

void SwarArrangerAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    synth.prepare(currentSampleRate);
    monoTemp.resize((size_t)std::max(512, samplesPerBlock), 0.0f);
    prevBeat = -1.0;
}

bool SwarArrangerAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        || layouts.getMainOutputChannelSet() == juce::AudioChannelSet::mono();
}

void SwarArrangerAudioProcessor::startAnalysis()
{
    const juce::ScopedLock sl(dataLock);
    internalPreviewPlaying.store(false);
    synth.allNotesOff();
    engine.resetAnalysis(currentSampleRate);
    isAnalyzing.store(true);
}

void SwarArrangerAudioProcessor::stopAndGenerate()
{
    isAnalyzing.store(false);

    int bpmMode = (int)apvts.getRawParameterValue("bpmMode")->load();
    double manualBpm = (double)apvts.getRawParameterValue("manualBpm")->load();
    int genreIdx = (int)apvts.getRawParameterValue("genre")->load();
    int pianoStyleIdx = (int)apvts.getRawParameterValue("pianoStyle")->load();
    int preIntroIdx = (int)apvts.getRawParameterValue("preIntro")->load();
    int outroIdx = (int)apvts.getRawParameterValue("outroBars")->load();

    int preBars = (preIntroIdx == 0) ? 0 : (preIntroIdx == 1 ? 4 : 8);
    int outBars = (outroIdx == 0) ? 4 : 8;

    const juce::ScopedLock sl(dataLock);
    arrangement = engine.buildArrangement(lastHostBpm, bpmMode, manualBpm,
                                          (swar::Genre)genreIdx, preBars, outBars,
                                          (swar::PianoStyle)pianoStyleIdx);
    synth.allNotesOff();
    prevBeat = -1.0;
    currentPlayheadBeat.store(0.0);
}

void SwarArrangerAudioProcessor::toggleInternalPreview()
{
    bool next = !internalPreviewPlaying.load();
    internalPreviewPlaying.store(next);
    if (!next)
    {
        const juce::ScopedLock sl(dataLock);
        synth.allNotesOff();
    }
    else
    {
        currentPlayheadBeat.store(0.0);
        prevBeat = -0.001;
    }
}

juce::File SwarArrangerAudioProcessor::exportMidiToTemp(int trackFilter)
{
    auto snap = getArrangementSnapshot();
    juce::String suffix = (trackFilter == 0) ? "Indian_Piano_Chords"
                        : (trackFilter == 1) ? "Indian_Bass"
                        : (trackFilter == 2) ? "Indian_Strings_Pad"
                        : (trackFilter == 3) ? "Indian_Intro_Mid_Hook"
                                             : "Indian_Full_Song";

    juce::String fileName = "SwarArranger_" + suffix + "_" + juce::String((int)snap.bpm) + "BPM.mid";
    juce::File outFile = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(fileName);
    swar::IndianMusicEngine::exportMidiFile(snap, trackFilter, outFile);
    return outFile;
}

void SwarArrangerAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();

    // 1. Read DAW Transport
    bool hostPlaying = false;
    double hostPpq = 0.0;

    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            if (pos->getBpm().hasValue())
                lastHostBpm = *pos->getBpm();
            hostPlaying = pos->getIsPlaying();
            if (pos->getPpqPosition().hasValue())
                hostPpq = *pos->getPpqPosition();
        }
    }

    // 2. Capture Vocal if Analyzing
    if (isAnalyzing.load() && numChannels > 0)
    {
        if ((int)monoTemp.size() < numSamples)
            monoTemp.resize((size_t)numSamples);

        for (int i = 0; i < numSamples; ++i)
        {
            float sum = 0.0f;
            for (int ch = 0; ch < numChannels; ++ch)
                sum += buffer.getSample(ch, i);
            monoTemp[(size_t)i] = sum / (float)numChannels;
        }

        const juce::ScopedLock sl(dataLock);
        engine.pushAudioBlock(monoTemp.data(), numSamples);
        return; // Keep vocal dry during analysis
    }

    // 3. Playback Generated Arrangement (DAW Sync OR Internal Preview)
    bool shouldPlay = hostPlaying || internalPreviewPlaying.load();
    bool muted = apvts.getRawParameterValue("muteMusic")->load() > 0.5f;

    if (!shouldPlay)
    {
        if (wasPlaying)
        {
            const juce::ScopedLock sl(dataLock);
            synth.allNotesOff();
            wasPlaying = false;
            prevBeat = -1.0;
        }
        return;
    }

    wasPlaying = true;
    const juce::ScopedLock sl(dataLock);

    double activeBpm = arrangement.bpm > 40.0 ? arrangement.bpm : 110.0;
    double beatsInBlock = ((double)numSamples / currentSampleRate) * (activeBpm / 60.0);
    double totalBeats = (double)std::max(4, arrangement.totalBars) * 4.0;

    double startBeat = hostPlaying ? std::fmod(std::max(0.0, hostPpq), totalBeats)
                                   : currentPlayheadBeat.load();
    double endBeat = startBeat + beatsInBlock;

    if (endBeat >= totalBeats)
    {
        synth.allNotesOff();
        endBeat = std::fmod(endBeat, totalBeats);
        startBeat = 0.0;
    }

    for (const auto& n : arrangement.notes)
    {
        double noteEnd = n.startBeat + n.durationBeats;
        int ch = n.track + 1;

        if (n.startBeat >= startBeat && n.startBeat < endBeat)
        {
            synth.noteOn(n.track, n.midiNote, n.velocity);
            midiMessages.addEvent(juce::MidiMessage::noteOn(ch, n.midiNote, n.velocity), 0);
        }
        if (noteEnd >= startBeat && noteEnd < endBeat)
        {
            synth.noteOff(n.track, n.midiNote);
            midiMessages.addEvent(juce::MidiMessage::noteOff(ch, n.midiNote), 0);
        }
    }

    currentPlayheadBeat.store(endBeat);
    prevBeat = endBeat;

    if (!muted)
    {
        float pVol = apvts.getRawParameterValue("pianoVol")->load();
        float bVol = apvts.getRawParameterValue("bassVol")->load();
        float dVol = apvts.getRawParameterValue("padVol")->load();
        float hVol = apvts.getRawParameterValue("hookVol")->load();
        synth.renderAdd(buffer, pVol, bVol, dVol, hVol);
    }
}

void SwarArrangerAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, destData);
}

void SwarArrangerAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (xml && xml->hasTagName(apvts.state.getType()))
        apvts.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessorEditor* SwarArrangerAudioProcessor::createEditor()
{
    return new SwarArrangerAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SwarArrangerAudioProcessor();
}
