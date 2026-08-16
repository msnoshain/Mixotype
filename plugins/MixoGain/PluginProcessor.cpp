#include "PluginProcessor.h"
#include "PluginEditor.h"

MixoGainAudioProcessor::MixoGainAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Parameters", createParameterLayout())
{
    gainParam = apvts.getRawParameterValue ("gain");
}

MixoGainAudioProcessor::~MixoGainAudioProcessor() = default;

juce::AudioProcessorValueTreeState::ParameterLayout MixoGainAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "gain", 1 },
        "Gain",
        juce::NormalisableRange<float> (-20.0f, 20.0f, 0.1f), // 0 dB 位于行程中点 → 旋钮 12 点方向
        0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));
    return layout;
}

void MixoGainAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sampleRate;
    spec.maximumBlockSize = juce::uint32 (samplesPerBlock);
    spec.numChannels = juce::uint32 (getTotalNumOutputChannels());
    gainProcessor.prepare (spec);
    gainProcessor.setRampDurationSeconds (0.05); // 50ms 增益斜坡，避免参数跳变爆音
}

void MixoGainAudioProcessor::releaseResources()
{
    gainProcessor.reset();
}

void MixoGainAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    gainProcessor.setGainDecibels (gainParam->load());

    juce::dsp::AudioBlock<float> block (buffer);
    juce::dsp::ProcessContextReplacing<float> context (block);
    gainProcessor.process (context);
}

juce::AudioProcessorEditor* MixoGainAudioProcessor::createEditor()
{
    return new MixoGainAudioProcessorEditor (*this);
}

bool MixoGainAudioProcessor::hasEditor() const { return true; }

const juce::String MixoGainAudioProcessor::getName() const { return "MixoGain"; }

bool MixoGainAudioProcessor::acceptsMidi() const   { return false; }
bool MixoGainAudioProcessor::producesMidi() const  { return false; }
double MixoGainAudioProcessor::getTailLengthSeconds() const { return 0.0; }

int MixoGainAudioProcessor::getNumPrograms() { return 1; }
int MixoGainAudioProcessor::getCurrentProgram() { return 0; }
void MixoGainAudioProcessor::setCurrentProgram (int) {}
const juce::String MixoGainAudioProcessor::getProgramName (int) { return {}; }
void MixoGainAudioProcessor::changeProgramName (int, const juce::String&) {}

void MixoGainAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::MemoryOutputStream stream (destData, false);
    apvts.state.writeToStream (stream);
}

void MixoGainAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto tree = juce::ValueTree::readFromData (data, (size_t) sizeInBytes);
    if (tree.isValid())
        apvts.replaceState (tree);
}

// 入口（JUCE 插件客户端要求，签名与官方模板一致）
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MixoGainAudioProcessor();
}
