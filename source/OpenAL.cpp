/// SPDX-License-Identifier: GPL-3.0-or-later
#include "Audible.hpp"
#include <Langulus/Math/Tags.hpp>
#include <Langulus/Factory.hpp>
#include <Langulus/LocalMemberAbilities.hpp>
#define AL_ALEXT_PROTOTYPES
#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

namespace OpenAudio
{
   using namespace Langulus;
   using namespace Langulus::Things;

   static void Check(const char* operation) {
      if (auto error = alGetError(); error != AL_NO_ERROR)
         throw std::runtime_error(std::string(operation) + ": " + alGetString(error));
   }

   struct Current {
      ALCcontext* previous = alcGetThreadContext();
      explicit Current(ALCcontext* context) {
         if (!alcSetThreadContext(context))
            throw std::runtime_error("Cannot activate OpenAL context");
      }
      ~Current() {
         if (!alcSetThreadContext(previous))
            Logger::Error("Cannot restore OpenAL context");
      }
   };

   struct Device {
      std::unique_ptr<ALCdevice, decltype(&alcCloseDevice)> device {alcOpenDevice(nullptr), alcCloseDevice};
      std::unique_ptr<ALCcontext, decltype(&alcDestroyContext)> context {nullptr, alcDestroyContext};
      Device() {
         if (!device)
            throw std::runtime_error("Cannot open default OpenAL device");
         context.reset(alcCreateContext(device.get(), nullptr));
         if (!context)
            throw std::runtime_error("Cannot create OpenAL context");
      }
   };

   // Native resources are always accessed and released with their context current.
   struct Voice {
      static constexpr size_t Chunk = 2048;
      ALuint source {};
      std::array<ALuint, 3> buffers {};
      SoundFormat format;
      std::unique_ptr<SoundStream> stream;
      uint64_t remaining;
      bool loop;
      bool paused = false;
      std::vector<int16_t> scratch;

      Voice(Sound const& sound, bool looping)
         : format {sound.GetFormat()}, stream {sound.OpenStream()}, remaining {format.frames}, loop {looping} {
         if (!stream || !format.frames || !format.sampleRate ||
             format.sampleRate > std::numeric_limits<ALsizei>::max() ||
             (format.channels != 1 && format.channels != 2))
            throw std::invalid_argument("OpenAL requires non-empty mono or stereo PCM");
         alGenSources(1, &source);
         Check("Create audio source");
      }
      ~Voice() {
         alDeleteSources(1, &source);
         if (buffers[0])
            alDeleteBuffers(static_cast<ALsizei>(buffers.size()), buffers.data());
         if (auto error = alGetError(); error != AL_NO_ERROR)
            Logger::Error("Failed to release OpenAL voice: ", error);
      }

      size_t Read(std::span<int16_t> out) {
         size_t filled = 0;
         while (filled < out.size() && remaining) {
            const auto wanted = static_cast<size_t>(std::min<uint64_t>(remaining, (out.size() - filled) / format.channels));
            const auto frames = stream->Read(out.subspan(filled, wanted * format.channels));
            if (!frames || frames > wanted)
               throw std::runtime_error("PCM stream length does not match the sound format");
            filled += frames * format.channels;
            remaining -= frames;
         }
         return filled;
      }

      void Upload(ALuint id, std::span<const int16_t> pcm) {
         alBufferData(id, format.channels == 1 ? AL_FORMAT_MONO16 : AL_FORMAT_STEREO16,
                      pcm.data(), static_cast<ALsizei>(pcm.size_bytes()), static_cast<ALsizei>(format.sampleRate));
         Check("Upload PCM");
      }

      bool Queue(ALuint id) {
         size_t samples = 0;
         while (samples < scratch.size()) {
            if (!remaining) {
               if (!loop) break;
               stream->Rewind();
               remaining = format.frames;
            }
            samples += Read(std::span {scratch}.subspan(samples));
         }
         if (!samples) return false;
         Upload(id, std::span {scratch}.first(samples));
         alSourceQueueBuffers(source, 1, &id);
         Check("Queue PCM");
         return true;
      }

      void Start(PlaybackMode mode) {
         alGenBuffers(static_cast<ALsizei>(buffers.size()), buffers.data());
         Check("Create audio buffers");
         if (mode == PlaybackMode::Buffered) {
            if (format.frames > std::numeric_limits<ALsizei>::max() / sizeof(int16_t) / format.channels)
               throw std::length_error("Sound exceeds OpenAL buffer capacity; use streamed playback");
            std::vector<int16_t> pcm(static_cast<size_t>(format.frames) * format.channels);
            Read(pcm);
            Upload(buffers[0], pcm);
            alSourcei(source, AL_BUFFER, static_cast<ALint>(buffers[0]));
            alSourcei(source, AL_LOOPING, loop);
            stream.reset();
         }
         else {
            scratch.resize(Chunk * format.channels);
            for (auto id : buffers)
               if (!Queue(id)) break;
         }
         alSourcePlay(source);
         Check("Start playback");
      }

      void Update() {
         if (!stream || paused)
            return;
         ALint processed {};
         alGetSourcei(source, AL_BUFFERS_PROCESSED, &processed);
         Check("Query processed buffers");
         while (processed--) {
            ALuint id;
            alSourceUnqueueBuffers(source, 1, &id);
            Check("Unqueue played PCM");
            Queue(id);
         }
         ALint queued {}, state {};
         alGetSourcei(source, AL_BUFFERS_QUEUED, &queued);
         alGetSourcei(source, AL_SOURCE_STATE, &state);
         if (queued && state == AL_STOPPED)
            alSourcePlay(source); // Recover after a late runtime update.
         Check("Update streamed playback");
      }
   };

   struct Backend;
   struct Source final : AudioSource, ProducedFrom<Backend> {
      using CTTI_Abstract = No;
      using CTTI_Bases = AudioSource;
      using CTTI_Producer = Backend;
      ALCcontext* context;
      AudioVector position {};
      bool spatial = false;
      float gain = 1;
      std::unique_ptr<Voice> voice;

      Source(Backend const*, Neat const&);
      ~Source() override { if (voice) Stop(); }
      void Teardown() override {
         Stop();
         ProducedFrom<Backend>::Teardown();
         Part::Teardown();
      }
      void Play(Sound const& sound, PlaybackMode mode, bool loop) override {
         if (spatial && sound.GetFormat().channels != 1)
            throw std::invalid_argument("Spatial playback requires a mono sound");
         Current current {context};
         auto next = std::make_unique<Voice>(sound, loop);
         alSourcei(next->source, AL_SOURCE_RELATIVE, !spatial);
         alSourcefv(next->source, AL_POSITION, position.data());
         alSourcef(next->source, AL_GAIN, gain);
         Check("Configure audio source");
         next->Start(mode);
         voice = std::move(next);
      }
      void Stop() override {
         if (voice) {
            Current current {context};
            voice.reset();
         }
      }
      PlaybackState GetState() const override {
         if (!voice) return PlaybackState::Stopped;
         Current current {context};
         ALint state;
         alGetSourcei(voice->source, AL_SOURCE_STATE, &state);
         Check("Query playback state");
         if (state == AL_PAUSED) return PlaybackState::Paused;
         if (state == AL_PLAYING || (voice->stream && (voice->remaining || voice->loop)))
            return PlaybackState::Playing;
         return PlaybackState::Stopped;
      }
      void Pause() override {
         if (GetState() != PlaybackState::Playing) return;
         Current current {context};
         voice->Update();
         alSourcePause(voice->source);
         Check("Pause playback");
         voice->paused = true;
      }
      void Resume() override {
         if (!voice || !voice->paused) return;
         Current current {context};
         alSourcePlay(voice->source);
         Check("Resume playback");
         voice->paused = false;
      }
      void Locate(bool world, AudioVector at) {
         if (!std::ranges::all_of(at, [](float x) { return std::isfinite(x); }))
            throw std::invalid_argument("Audio position must be finite");
         if (voice) {
            if (world && voice->format.channels != 1)
               throw std::invalid_argument("Spatial playback requires a mono sound");
            Current current {context};
            alSourcei(voice->source, AL_SOURCE_RELATIVE, !world);
            alSourcefv(voice->source, AL_POSITION, at.data());
            Check("Position audio source");
         }
         position = at;
         spatial = world;
      }
      void SetPosition(AudioVector at) override { Locate(true, at); }
      void SetListenerRelative() override { Locate(false, {}); }
      void SetGain(float value) override {
         if (!std::isfinite(value) || value < 0)
            throw std::invalid_argument("Audio gain must be finite and non-negative");
         if (voice) {
            Current current {context};
            alSourcef(voice->source, AL_GAIN, value);
            Check("Set audio gain");
         }
         gain = value;
      }
   };

   struct Backend final : AudioModule {
      using CTTI_Abstract = No;
      using CTTI_Bases = AudioModule;
      Device output;
      TFactory<Source> sources;
      TFactory<Audible> audibles;

      Backend(Runtime* rt, Neat const&) : Downcastable {this}, Module {rt} {}
      void Create(Verb& verb) {
         sources.Create(this, verb);
         audibles.Create(this, verb);
      }
      void Teardown() override {
         audibles.Teardown();
         sources.Teardown();
      }
      bool Update(Time) override {
         Current current {output.context.get()};
         for (auto& source : sources)
            if (source.voice) source.voice->Update();
         for (auto& audible : audibles) audible.Update();
         return true;
      }
      void SetListener(AudioVector at, AudioVector forward, AudioVector up) override {
         const auto finite = [](float x) { return std::isfinite(x); };
         if (!std::ranges::all_of(at, finite) || !std::ranges::all_of(forward, finite)
         || !std::ranges::all_of(up, finite))
            throw std::invalid_argument("Audio listener coordinates must be finite");
         if (forward[1]*up[2] == forward[2]*up[1] && forward[2]*up[0] == forward[0]*up[2]
         && forward[0]*up[1] == forward[1]*up[0])
            throw std::invalid_argument("Listener forward and up must span a plane");
         Current current {output.context.get()};
         const float orientation[] = {forward[0], forward[1], forward[2], up[0], up[1], up[2]};
         alListenerfv(AL_POSITION, at.data());
         alListenerfv(AL_ORIENTATION, orientation);
         Check("Position audio listener");
      }
   };

   Source::Source(Backend const* backend, Neat const& desc)
      : Downcastable {this}, ProducedFrom {backend, desc}, context {backend->output.context.get()} {
      Couple(desc);
   }

   Audible::Audible(Backend const* backend, Neat const& desc)
      : Downcastable {this}, ProducedFrom {backend, desc} {
      Couple(desc);
   }
   Audible::~Audible() { Stop(); }
   void Audible::Teardown() {
      Stop();
      ProducedFrom<Backend>::Teardown();
      Part::Teardown();
   }
   void Audible::Stop() {
      if (voices.empty()) return;
      Current current {GetProducer()->output.context.get()};
      voices.clear();
   }
   void Audible::Pause(bool pause) {
      Current current {GetProducer()->output.context.get()};
      for (auto& [key, voice] : voices) {
         ALint state;
         alGetSourcei(voice->source, AL_SOURCE_STATE, &state);
         if (pause && state == AL_PLAYING) alSourcePause(voice->source);
         if (!pause && state == AL_PAUSED) alSourcePlay(voice->source);
         Check("Pause or resume audible");
      }
   }

   static void Position(Voice& voice, Instance const& instance) {
      const auto p = instance.GetModelTransform().GetPosition();
      alSource3f(voice.source, AL_POSITION, p[0], p[1], p[2]);
      Check("Position audible instance");
   }

   size_t Audible::Play() {
      Current current {GetProducer()->output.context.get()};
      decltype(voices) next;
      for (auto owner : GetOwners()) {
         const auto* sound = dynamic_cast<const Sound*>(owner->GetPartMeta(MetaDataOf<Sound>()));
         if (!sound) throw std::invalid_argument("An audible needs a Sound on its Thing");
         auto start = [&](Instance const* instance) {
            if (instance && sound->GetFormat().channels != 1)
               throw std::invalid_argument("Instanced audibles require mono sound");
            auto voice = std::make_unique<Voice>(*sound, false);
            alSourcei(voice->source, AL_SOURCE_RELATIVE, !instance);
            if (instance) Position(*voice, *instance);
            voice->Start(PlaybackMode::Buffered);
            next.emplace(Emitter{owner, instance}, std::move(voice));
         };
         bool instanced = false;
         for (auto part : owner->GetParts())
            if (auto* body = dynamic_cast<const Instance*>(part)) {
               start(body);
               instanced = true;
            }
         if (!instanced) start(nullptr);
      }
      voices.swap(next);
      return voices.size();
   }

   void Audible::Update() {
      // Owners and their physical instances can disappear between updates.
      for (auto it = voices.begin(); it != voices.end();) {
         const auto [owner, body] = it->first;
         bool attached = false;
         for (auto candidate : GetOwners()) {
            if (candidate != owner) continue;
            if (!body) attached = true;
            else for (auto part : candidate->GetParts())
               if (part == body) { attached = true; break; }
            break;
         }
         ALint state;
         alGetSourcei(it->second->source, AL_SOURCE_STATE, &state);
         Check("Query audible instance");
         if (!attached || state == AL_STOPPED) it = voices.erase(it);
         else {
            if (body) Position(*it->second, *body);
            ++it;
         }
      }
   }
}

LANGULUS_DEFINE_MODULE(OpenAudio::Backend, 8, "OpenAL",
   "Buffered, streaming and positional audio playback", "", Langulus::Things::AudioModule,
   Langulus::Things::AudioSource, OpenAudio::Source, OpenAudio::Audible,
   Langulus::Tags::Place, Langulus::Verbs::Play, Langulus::Verbs::Pause)
