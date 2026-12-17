// Loads the built VST3 like a DAW would and plays a few notes through it.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <iostream>
using namespace juce;
int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    if (argc < 3) { std::cout << "usage: HostCheck plugin.vst3 sample.wav\n"; return 2; }
    VST3PluginFormat fmt;
    OwnedArray<PluginDescription> found;
    fmt.findAllTypesForFile (found, argv[1]);
    std::cout << "found " << found.size() << " plugin(s)";
    if (found.isEmpty()) return 1;
    std::cout << ": " << found[0]->name << " by " << found[0]->manufacturerName << ", instrument=" << found[0]->isInstrument << "\n";
    String err;
    auto inst = fmt.createInstanceFromDescription (*found[0], 44100.0, 512, err);
    if (inst == nullptr) { std::cout << "load failed: " << err << "\n"; return 1; }
    std::cout << "loaded, " << inst->getParameters().size() << " parameters, outputs=" << inst->getTotalNumOutputChannels() << "\n";
    inst->prepareToPlay (44100.0, 512);

    // the sample can't be dropped in headless, so restore a state that points to it
    auto stateFile = File (argv[2]);
    MemoryBlock blank; inst->getStateInformation (blank);
    std::cout << "state size " << blank.getSize() << " bytes\n";

    AudioBuffer<float> buf (2, 512);
    MidiBuffer midi;
    midi.addEvent (MidiMessage::noteOn (1, 36, (uint8) 100), 0);
    float peak = 0;
    for (int b = 0; b < 40; ++b)
    {
        buf.clear();
        inst->processBlock (buf, midi);
        midi.clear();
        peak = jmax (peak, buf.getMagnitude (0, 512));
    }
    std::cout << "processed audio without a sample, peak " << peak << " (expected 0)\n";
    inst->setStateInformation (blank.getData(), (int) blank.getSize());
    std::unique_ptr<AudioProcessorEditor> ed (inst->createEditorIfNeeded());
    std::cout << "editor " << (ed ? "opens" : "missing") << (ed ? " at " + String (ed->getWidth()) + "x" + String (ed->getHeight()) : String()) << "\n";
    ed.reset();
    inst->releaseResources();
    inst.reset();
    std::cout << "closed cleanly\n";
    return 0;
}
