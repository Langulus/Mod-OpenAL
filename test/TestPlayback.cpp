/// SPDX-License-Identifier: GPL-3.0-or-later
#include <Langulus/CppAPI/Audio.hpp>
#include <Langulus/CppAPI/Physical.hpp>
#include <Langulus/Testing.hpp>
#include <chrono>
#include <thread>

using namespace Langulus;
using namespace std::chrono_literals;

TEST_CASE("Flow sound assets play once per physical instance") {
   auto root = Things::Thing::Root("FileSystem", "ArtSound", "OpenAL", "Physics");
   auto bell = root.CreateChild();
   auto add = [&](const char* code) {
      auto recipe = Flow::Code{Text{code}}.Parse().As<Recipe>();
      REQUIRE(bell->CreatePartToken(recipe.GetTarget().GetName(), Absorb, recipe.GetDescriptor()).GetCount() == 1);
   };
   add("Sound(`pulse.wav`)");
   add("OpenAudio::Audible()");
   auto* audible = bell->GetPartMeta("OpenAudio::Audible");
   REQUIRE(audible);
   auto send = [&](const char* code) {
      auto verb = Flow::Code{Text{code}}.Parse(false).As<Verb>().In(audible);
      REQUIRE(verb.Run());
      return verb.GetOutput();
   };
   CHECK(send("play").As<size_t>() == 1);
   root.CreatePart<Things::World>();
   add("Euclidean::Instance(place(1, 0, 3))");
   add("Euclidean::Instance(place(4, 2, 3))");
   CHECK(send("play").As<size_t>() == 2);
   send("pause");
   REQUIRE(root.Update(10ms));
   send("resume");
   send("stop");
}

TEST_CASE("OpenAL plays sound assets, refills streams and supports positioning") {
   auto root = Things::Thing::Root<false>("FileSystem", "ArtSound", "OpenAL");
   auto mono = root.CreatePart<Things::Sound>("pulse.wav");
   auto stereo = root.CreatePart<Things::Sound>("tone.ogg");
   auto part = root.CreatePart<Things::AudioSource>();
   auto& source = part.As<Things::AudioSource>();
   using enum Things::PlaybackState;
   REQUIRE(source.GetState() == Stopped);
   auto& modules = root.GetRuntime()->GetModules<Things::AudioModule>();
   REQUIRE(modules.GetCount() == 1);
   auto* audio = dynamic_cast<Things::AudioModule*>(const_cast<Things::Module*>(modules[0]));
   REQUIRE(audio);
   audio->SetListener({0, 0, 1}, {0, 0, -1}, {0, 1, 0});
   source.SetPosition({2, 0, -3});
   source.SetGain(0.25f);
   REQUIRE_THROWS(source.SetGain(-1));
   REQUIRE_THROWS(source.Play(stereo.As<Things::Sound>()));
   source.Play(mono.As<Things::Sound>(), Things::PlaybackMode::Buffered, true);
   REQUIRE(source.GetState() == Playing);
   source.Pause();
   REQUIRE(source.GetState() == Paused);
   source.Resume();
   REQUIRE(source.GetState() == Playing);
   source.Stop();
   REQUIRE(source.GetState() == Stopped);
   source.SetListenerRelative();
   source.Play(stereo.As<Things::Sound>(), Things::PlaybackMode::Streamed);
   // Three initial buffers cover only 6144 of the clip's 7680 frames.
   std::this_thread::sleep_for(400ms);
   root.Update({});
   REQUIRE(source.GetState() == Playing);
   const auto deadline = std::chrono::steady_clock::now() + 3s;
   while (source.GetState() != Stopped && std::chrono::steady_clock::now() < deadline) {
      std::this_thread::sleep_for(10ms);
      root.Update({});
   }
   REQUIRE(source.GetState() == Stopped);
   source.Play(mono.As<Things::Sound>(), Things::PlaybackMode::Streamed, true);
   for (int i = 0; i != 3; ++i) {
      std::this_thread::sleep_for(150ms);
      root.Update({});
      REQUIRE(source.GetState() == Playing);
   }
   source.Stop();
}
