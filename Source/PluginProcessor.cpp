#include "PluginProcessor.h"
#include "PluginEditor.h"

BrisaProcessor::BrisaProcessor()
    : AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Out", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", layout()) {}

juce::AudioProcessorValueTreeState::ParameterLayout BrisaProcessor::layout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    auto add = [&l] (const char* id, const char* name, float lo, float hi, float def, float centre)
    {
        juce::NormalisableRange<float> r (lo, hi);
        if (centre > 0) r.setSkewForCentre (centre);
        l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name, r, def));
    };
    add ("airFreq",  "Frecuencia brillo",      3000, 16000, 8000, 7000);
    add ("airGain",  "Brillo dB",              0, 18, 4, 0);
    add ("comp",     "Compresion",             0, 1, 0.35f, 0);
    add ("satFreq",  "Frecuencia saturacion",  1000, 12000, 3500, 3500);
    add ("satDrive", "Saturacion",             0, 1, 0.0f, 0);
    return l;
}

bool BrisaProcessor::isBusesLayoutSupported (const BusesLayout& b) const
{
    auto out = b.getMainOutputChannelSet();
    return out == b.getMainInputChannelSet()
        && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

void BrisaProcessor::prepareToPlay (double sr, int block)
{
    maxBlock = juce::jmax (1, block);
    const auto ch = (juce::uint32) juce::jmax (1, getTotalNumOutputChannels());
    os = std::make_unique<juce::dsp::Oversampling<float>> (ch, 2,
            juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
    os->initProcessing ((size_t) maxBlock);
    setLatencySamples (juce::roundToInt (os->getLatencyInSamples()));

    airHP.prepare ({ sr, (juce::uint32) maxBlock, ch });
    satHP.prepare ({ sr * 4, (juce::uint32) maxBlock * 4, ch });
    dcHP.prepare  ({ sr * 4, (juce::uint32) maxBlock * 4, ch });
    for (auto* f : { &airHP, &satHP, &dcHP })
    {
        f->setType (juce::dsp::FirstOrderTPTFilterType::highpass);
        f->reset();
    }
    dcHP.setCutoffFrequency (20.0f);

    airGain.reset (sr, 0.03);
    drive.reset (sr * 4, 0.03);
    airGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (apvts.getRawParameterValue ("airGain")->load()));
    drive.setCurrentAndTargetValue (apvts.getRawParameterValue ("satDrive")->load());
    attack  = std::exp (-1.0f / (0.002f * (float) sr));
    release = std::exp (-1.0f / (0.080f * (float) sr));
    env = 0.0f;
}

void BrisaProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    auto p = [this] (const char* id) { return apvts.getRawParameterValue (id)->load(); };

    airHP.setCutoffFrequency (p ("airFreq"));
    satHP.setCutoffFrequency (p ("satFreq"));
    airGain.setTargetValue (juce::Decibels::decibelsToGain (p ("airGain")));
    drive.setTargetValue (p ("satDrive"));

    const float amount    = p ("comp");
    const float threshold = -18.0f - 24.0f * amount;
    const float slope     = 1.0f - 1.0f / (1.0f + 5.0f * amount);
    const int ch = buffer.getNumChannels();
    float maxReduction = 0.0f;

    juce::dsp::AudioBlock<float> whole (buffer);
    for (size_t start = 0; start < whole.getNumSamples(); start += (size_t) maxBlock)
    {
        auto block = whole.getSubBlock (start, juce::jmin ((size_t) maxBlock, whole.getNumSamples() - start));

        // 1) Brillo + compresion dinamica solo en la banda realzada (estereo enlazado)
        for (size_t i = 0; i < block.getNumSamples(); ++i)
        {
            float high[2] {}, peak = 0.0f;
            const float g = airGain.getNextValue();
            for (int c = 0; c < ch; ++c)
            {
                high[c] = airHP.processSample (c, block.getSample (c, (int) i));
                peak = juce::jmax (peak, std::abs (high[c] * g));
            }
            const float coef = peak > env ? attack : release;
            env = peak + coef * (env - peak);

            const float over = juce::jmax (0.0f, juce::Decibels::gainToDecibels (env) - threshold);
            const float reduction = over * slope;
            maxReduction = juce::jmax (maxReduction, reduction);
            const float total = g * juce::Decibels::decibelsToGain (-reduction);

            for (int c = 0; c < ch; ++c)
                block.addSample (c, (int) i, high[c] * (total - 1.0f));
        }

        // 2) Saturacion armonica con sobremuestreo 4x (suma solo la distorsion)
        auto up = os->processSamplesUp (block);
        for (size_t i = 0; i < up.getNumSamples(); ++i)
        {
            const float amt = drive.getNextValue();
            const float d = 1.0f + 15.0f * amt, bias = 0.25f;
            const float t = std::tanh (bias);
            const float norm = d * (1.0f - t * t);

            for (int c = 0; c < ch; ++c)
            {
                const float x = up.getSample (c, (int) i);
                const float h = satHP.processSample (c, x);
                const float residue = (std::tanh (d * h + bias) - t) / norm - h;
                up.setSample (c, (int) i, x + amt * dcHP.processSample (c, residue));
            }
        }
        os->processSamplesDown (block);
    }
    reductionDb.store (maxReduction);
}

void BrisaProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, dest);
}

void BrisaProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* BrisaProcessor::createEditor() { return new BrisaEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BrisaProcessor(); }
