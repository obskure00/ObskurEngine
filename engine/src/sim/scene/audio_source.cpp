#include "sim/scene/audio_source.hpp"

namespace obskur::scene {

void registerAudioComponents() {
    registerComponent<AudioSource>();
    markAssetField<AudioSource>("sound");
    registerEnum<AudioBus>("AudioBus", {{"Sfx", AudioBus::Sfx},
                                        {"Music", AudioBus::Music},
                                        {"Ambience", AudioBus::Ambience},
                                        {"Ui", AudioBus::Ui}});
}

} // namespace obskur::scene
