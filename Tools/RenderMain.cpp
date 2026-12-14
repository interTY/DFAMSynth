// Offline renderer for DFAM Synth: runs the real processor (no host, no GUI)
// and writes a WAV. Used to measure / audition sound changes.
//
//   DFAMRender --out file.wav [--state "DFAM Synth.settings" | preset.xml]
//              [--seconds 4] [--rate 48000] [--set id=value ...] [--beat N | --groove N | --basic N]
//              [--ui editor.png]   also renders the editor at design size to a PNG
//              [--save-preset file.xml]   writes the resulting state as a preset (no WAV needed)
//
// --set takes real (denormalised) values, e.g. --set fmAmount=1 --set seqRun=1
// --beat / --groove apply the randomizer with the given seed.

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "Randomizer.h"
#include "PluginEditor.h"

static bool loadState (DFAMSynthAudioProcessor& proc, const juce::File& file)
{
    auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr)
        return false;

    // Standalone settings file: <PROPERTIES><VALUE name="filterState" val="base64"/>
    if (xml->hasTagName ("PROPERTIES"))
    {
        for (auto* v : xml->getChildIterator())
            if (v->getStringAttribute ("name") == "filterState")
            {
                juce::MemoryBlock mb;
                mb.fromBase64Encoding (v->getStringAttribute ("val"));
                proc.setStateInformation (mb.getData(), (int) mb.getSize());
                return true;
            }
        return false;
    }

    // Preset file
    proc.loadPreset (file);
    return true;
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (argv[i]);

    double sampleRate = 48000.0;
    double seconds = 4.0;
    juce::File outFile, uiFile, presetFile;
    DFAMSynthAudioProcessor proc;

    for (int i = 0; i < args.size(); ++i)
    {
        const auto& a = args[i];
        auto next = [&] { return i + 1 < args.size() ? args[++i] : juce::String(); };

        if (a == "--out")          outFile = juce::File::getCurrentWorkingDirectory().getChildFile (next());
        else if (a == "--ui")      uiFile = juce::File::getCurrentWorkingDirectory().getChildFile (next());
        else if (a == "--seconds") seconds = next().getDoubleValue();
        else if (a == "--rate")    sampleRate = next().getDoubleValue();
        else if (a == "--state")
        {
            auto f = juce::File::getCurrentWorkingDirectory().getChildFile (next());
            if (! loadState (proc, f)) { std::cerr << "could not load state " << f.getFullPathName() << "\n"; return 1; }
        }
        else if (a == "--save-preset") presetFile = juce::File::getCurrentWorkingDirectory().getChildFile (next());
        else if (a == "--beat" || a == "--groove" || a == "--basic")
        {
            juce::Random rng (next().getLargeIntValue() * 0x9E3779B97F4A7C15LL + 12345);  // spread nearby seeds
            rng.nextInt(); rng.nextInt();
            if (a == "--beat")        Randomizer::randomizeBeat (proc.getAPVTS(), rng);
            else if (a == "--basic")  Randomizer::randomizeBasicBeat (proc.getAPVTS(), rng);
            else                      Randomizer::randomizeGroove (proc.getAPVTS(), rng);
            std::cout << proc.getAPVTS().state.getProperty ("presetName").toString() << "  ";
        }
        else if (a == "--set")
        {
            auto kv = next();
            auto id = kv.upToFirstOccurrenceOf ("=", false, false);
            auto* p = proc.getAPVTS().getParameter (id);
            if (p == nullptr) { std::cerr << "unknown parameter " << id << "\n"; return 1; }
            p->setValueNotifyingHost (p->convertTo0to1 (kv.fromFirstOccurrenceOf ("=", false, false).getFloatValue()));
        }
    }

    if (presetFile != juce::File())
    {
        // same format as the plugin's SAVE button
        auto xml = proc.getAPVTS().copyState().createXml();
        if (xml == nullptr || ! xml->writeTo (presetFile)) { std::cerr << "could not write " << presetFile.getFullPathName() << "\n"; return 1; }
        std::cout << "saved " << presetFile.getFullPathName() << "\n";
        if (outFile == juce::File() && uiFile == juce::File()) return 0;
    }

    if (uiFile != juce::File())
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
        editor->setSize (DFAMSynthAudioProcessorEditor::designWidth, DFAMSynthAudioProcessorEditor::designHeight);
        auto img = editor->createComponentSnapshot (editor->getLocalBounds());
        uiFile.deleteFile();
        juce::FileOutputStream os (uiFile);
        juce::PNGImageFormat().writeImageToStream (img, os);
        std::cout << "wrote " << uiFile.getFullPathName() << "  " << img.getWidth() << "x" << img.getHeight() << "\n";
        if (outFile == juce::File()) return 0;
    }

    if (outFile == juce::File())
    {
        std::cerr << "usage: DFAMRender --out file.wav [--state file] [--seconds s] [--set id=value]...\n";
        return 1;
    }

    const int block = 256;
    proc.setPlayConfigDetails (0, 2, sampleRate, block);
    proc.prepareToPlay (sampleRate, block);

    const int total = (int) (seconds * sampleRate);
    juce::AudioBuffer<float> out (2, total);
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = juce::jmin (block, total - pos);
        buf.setSize (2, n, false, false, true);
        midi.clear();
        proc.processBlock (buf, midi);
        for (int ch = 0; ch < 2; ++ch)
            out.copyFrom (ch, pos, buf, ch, 0, n);
    }

    outFile.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (outFile);
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (sampleRate)
                                                                              .withNumChannels (2)
                                                                              .withBitsPerSample (24));
    if (writer == nullptr) { std::cerr << "cannot write " << outFile.getFullPathName() << "\n"; return 1; }
    writer->writeFromAudioSampleBuffer (out, 0, total);

    std::cout << "wrote " << outFile.getFullPathName() << "  peak " << out.getMagnitude (0, total)
              << "  rms " << (out.getRMSLevel (0, 0, total) + out.getRMSLevel (1, 0, total)) * 0.5f << "\n";
    return 0;
}
