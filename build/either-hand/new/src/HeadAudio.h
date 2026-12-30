#pragma once
namespace tr {
// Head-relative sound panning. Once per frame: bind the SoundEffect hook and
// latch the headset's ear position and facing for the next frame's sounds.
void HeadAudioUpdate();
void HeadAudioShutdown();
// A shot really fired from this tracked muzzle (world units); its sound,
// played next at Lara's position, is moved here.
void HeadAudioShot(float x,float y,float z);
}
