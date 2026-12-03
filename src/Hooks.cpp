#include "Hooks.h"

#include "Preview.h"

namespace osl::Hooks
{
    namespace
    {
        // A call inside Main::Update that runs every frame on the main thread.
        // Scene lights don't use it: they're event driven.
        struct MainUpdate
        {
            static void Thunk()
            {
                Original();
                if (Preview::IsActive()) {
                    Preview::Update();
                }
            }
            static inline REL::Relocation<decltype(Thunk)> Original;
        };
    }

    void Install()
    {
        SKSE::AllocTrampoline(14);
        const REL::Relocation<std::uintptr_t> target{ RELOCATION_ID(35565, 36564), REL::VariantOffset(0x748, 0xC26, 0x7EE) };
        MainUpdate::Original = SKSE::GetTrampoline().write_call<5>(target.address(), MainUpdate::Thunk);
        logger::info("Hooks: installed on Main::Update");
    }
}
