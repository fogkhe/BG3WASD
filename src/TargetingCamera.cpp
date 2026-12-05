// SPDX-License-Identifier: GPL-3.0-or-later
// Client task discovery follows the WASDCharacterMovement draft's JumpCamera implementation.
#include "TargetingCamera.hpp"
#include "Settings.hpp"
#include "State.hpp"
#include "TargetingSession.hpp"

namespace
{
    struct Layout
    {
        DWORD timestamp;
        DWORD image_size;
        std::uintptr_t controller_update_slot;
        std::uintptr_t controller_update;
        std::uintptr_t character_vtable;
        std::uintptr_t spell_vtable;
        std::uintptr_t spell_update;
        std::uintptr_t spell_is_previewing;
        std::uintptr_t spell_is_limited;
    };

    constexpr Layout layouts[] = {
        { 1789998461, 0x65B5000, 0x591A228, 0x425F2C0, 0x56576A0, 0x56A4CC0,
          0x1FB50C0, 0x1488D10, 0x1FB5970 },
        { 1789998718, 0x683F000, 0x5B9B020, 0x4295A60, 0x566C2F0, 0x56B9920,
          0x1FB6230, 0x1489D10, 0x1FB6AE0 },
    };

    using Update = std::uint64_t (*)(void*, void*);
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const Layout* layout = nullptr;
    Update original_update = nullptr;
    std::mutex actor_mutex;
    const std::uint8_t* active_actor = nullptr;
    TargetingSession session;

    template <class T> T Read(const std::uint8_t* address)
    {
        T value;
        std::memcpy(&value, address, sizeof(value));
        return value;
    }

    bool IsSpellTask(const std::uint8_t* task, const std::uint8_t* actor)
    {
        return task && Read<std::uintptr_t>(task) == base + layout->spell_vtable &&
               Read<std::uint32_t>(task + 0x80) == 4 &&
               Read<const std::uint8_t*>(task + 0x68) == actor;
    }

    bool IsCharacter(const std::uint8_t* actor, std::int64_t character)
    {
        return actor && Read<std::uintptr_t>(actor) == base + layout->character_vtable &&
               Read<std::int64_t>(actor + 0x10) == character;
    }

    const std::uint8_t* FindActor(const std::uint8_t* controller, std::int64_t character)
    {
        __try
        {
            const auto* actor = Read<const std::uint8_t*>(controller + 0x68);
            return IsCharacter(actor, character) ? actor : nullptr;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return nullptr;
        }
    }

    bool ObserveTasks(const std::uint8_t* actor, TargetingObservation& observation)
    {
        __try
        {
            if (!IsCharacter(actor, observation.character))
            {
                return false;
            }

            const auto* input = Read<const std::uint8_t*>(actor + 0xA0);
            if (input)
            {
                const auto* preview = Read<const std::uint8_t*>(input + 0x58);
                observation.selecting = IsSpellTask(preview, actor) &&
                    TargetingSession::IsExplicitPreview(preview[0xE8] != 0, (preview[0x321] & 1) != 0,
                        Read<std::uint32_t>(preview + 0x84));
                observation.executing = IsSpellTask(Read<const std::uint8_t*>(input + 0x50), actor);
            }
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    std::uint64_t ObserveControllerUpdate(void* controller, void* game_time)
    {
        auto* state = State::GetSingleton();
        const auto character = state->active_character;
        const auto result = original_update(controller, game_time);
        if (character && state->active_character == character)
        {
            if (const auto* actor = FindActor(static_cast<const std::uint8_t*>(controller), character))
            {
                const std::lock_guard lock(actor_mutex);
                active_actor = actor;
            }
        }
        return result;
    }

    const Layout* FindLayout()
    {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
        for (const auto& candidate : layouts)
        {
            if (candidate.timestamp != nt->FileHeader.TimeDateStamp ||
                candidate.image_size != nt->OptionalHeader.SizeOfImage)
            {
                continue;
            }

            const auto* table = reinterpret_cast<const std::uintptr_t*>(base + candidate.spell_vtable);
            if (table[18] == base + candidate.spell_update &&
                table[21] == base + candidate.spell_is_previewing &&
                table[22] == base + candidate.spell_is_limited &&
                *reinterpret_cast<const std::uintptr_t*>(base + candidate.controller_update_slot) ==
                    base + candidate.controller_update)
            {
                return &candidate;
            }
        }
        return nullptr;
    }
}

void TargetingCamera::Init()
{
    layout = FindLayout();
    if (!layout)
    {
        WARN("Targeting camera unavailable: unverified client task layout.");
        return;
    }

    const auto slot = base + layout->controller_update_slot;
    dku::Hook::VMTHookHandle hook(slot, AsAddress(&ObserveControllerUpdate), 0);
    original_update = hook.GetOldFunction<Update>();
    hook.Enable();
    INFO("Targeting camera ready.");
}

bool TargetingCamera::IsActive()
{
    if (!layout || !Settings::GetSingleton()->IsTargetingCameraEnabled())
    {
        session = {};
        return false;
    }

    const std::uint8_t* actor;
    {
        const std::lock_guard lock(actor_mutex);
        actor = active_actor;
    }

    // Sample tasks on the input tick, even when the movement controller is idle.
    const auto character = State::GetSingleton()->active_character;
    const auto now = SDL_GetTicks();
    TargetingObservation observation{ character, now };
    if (!ObserveTasks(actor, observation))
    {
        observation = {};
    }
    return session.Update(observation, character, now);
}

void TargetingCamera::ResetActor()
{
    const std::lock_guard lock(actor_mutex);
    active_actor = nullptr;
}
