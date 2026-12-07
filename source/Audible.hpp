/// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <Langulus/CppAPI/Audio.hpp>
#include <Langulus/CppAPI/Physical.hpp>
#include <Langulus/LocalMemberAbilities.hpp>
#include <map>

LANGULUS_DEFINE_VERB(Play, Stop, 0, "Start or stop the sound on this audible");
LANGULUS_DEFINE_VERB(Pause, Resume, 0, "Suspend or resume the active voices on this audible");

namespace OpenAudio {
   using namespace Langulus;
   using namespace Langulus::Things;
   struct Backend;
   struct Voice;

   struct Audible final : Part, ProducedFrom<Backend> {
      using CTTI_Abstract = No;
      using CTTI_Bases = Part;
      using CTTI_Producer = Backend;

      Audible(Backend const*, Neat const&);
      ~Audible();
      void Teardown() override;
      size_t Play();
      void Stop();
      void Pause(bool);
      void Update();

   private:
      using Emitter = std::pair<Thing const*, Instance const*>;
      std::map<Emitter, std::unique_ptr<Voice>> voices;
   };
}

namespace Langulus::CTTI {
   LglsImplementAbilitiesFor(OpenAudio::Audible) {
      using Can = Verbs::Play;
      static bool Default(OpenAudio::Audible& self, Can& verb) {
         if (verb.GetMass() > 0) verb << self.Play(); else self.Stop();
         verb.Done();
         return true;
      }
   };
   LglsImplementAbilitiesFor(OpenAudio::Audible) {
      using Can = Verbs::Pause;
      static bool Default(OpenAudio::Audible& self, Can& verb) {
         self.Pause(verb.GetMass() > 0);
         verb.Done();
         return true;
      }
   };
}
