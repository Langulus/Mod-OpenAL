# OpenAL

`OpenAL` plays any `Things::Sound` through OpenAL Soft. It does not depend on
the concrete ArtSound implementation. Load `FileSystem` and `ArtSound` as well
when playing WAV or Ogg Vorbis assets.

```cpp
#include <Langulus/CppAPI/Audio.hpp>

auto root = Things::Thing::Root<false>("FileSystem", "ArtSound", "OpenAL");
auto clip = root.CreatePart<Things::Sound>("footsteps.ogg");
auto part = root.CreatePart<Things::AudioSource>();
auto& source = part.As<Things::AudioSource>();
source.SetPosition({2, 0, -3});
source.Play(clip.As<Things::Sound>(), Things::PlaybackMode::Streamed, true);
// Call root.Update(dt) each frame to refill streamed sources.
```

Buffered playback uploads the whole clip once. Streamed playback queues three
buffers of up to 2,048 frames per source and decodes more as buffers finish.
Call `Pause`, `Resume`, or `Stop` on the source; `Play` replaces its current
clip. Regular runtime updates avoid audible gaps. Sources are listener-relative
by default. Use mono assets for world-space positioning; stereo assets preserve
their channels and cannot be positioned. The audio module's `SetListener` takes
a position, forward direction and up direction in right-handed coordinates.
Call playback and listener methods on the runtime's update thread.

The module reports device initialization errors rather than silently switching
to a dummy output. Its CTest integration test explicitly selects OpenAL Soft's
null driver, so it can also run on systems without speakers.
