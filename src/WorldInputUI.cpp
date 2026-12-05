#include "WorldInputUI.hpp"

namespace
{
    struct Layout
    {
        DWORD timestamp;
        DWORD image_size;
        std::uintptr_t resources;
        std::uintptr_t ui_vtable;
        std::uintptr_t is_modal;
        std::uintptr_t get_player;
        std::uintptr_t live_states;
        std::uintptr_t disable_flag;
    };

    // Both Patch 8 executables use the same UI object and state-machine layout.
    constexpr Layout layouts[] = {
        { 1789998461, 0x65B5000, 0x6047958, 0x555F068, 0x1216F10, 0x3BAACE0, 0x20C5CA5, 0x20C60F3 },
        { 1789998718, 0x683F000, 0x62D10D8, 0x5573B50, 0x1217F20, 0x3BAAFE0, 0x20C6AC5, 0x20C6F13 },
    };

    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));

    template <class T> T Read(const std::uint8_t* address)
    {
        T value;
        std::memcpy(&value, address, sizeof(value));
        return value;
    }

    const Layout* FindLayout()
    {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
        constexpr std::uint8_t live_states[] = { 0x48, 0x8D, 0x99, 0xF0, 0, 0, 0 };
        constexpr std::uint8_t disable_flag[] = {
            0x0F, 0xB6, 0x4F, 0x58, 0x80, 0xE1, 0xFE, 0x0A, 0xC1, 0x88, 0x47, 0x58
        };
        for (const auto& layout : layouts)
        {
            if (layout.timestamp == nt->FileHeader.TimeDateStamp &&
                layout.image_size == nt->OptionalHeader.SizeOfImage &&
                Read<std::uintptr_t>(reinterpret_cast<const std::uint8_t*>(base + layout.ui_vtable + 0x20)) ==
                    base + layout.is_modal &&
                std::memcmp(AsPointer(base + layout.live_states), live_states, sizeof(live_states)) == 0 &&
                std::memcmp(AsPointer(base + layout.disable_flag), disable_flag, sizeof(disable_flag)) == 0)
            {
                return &layout;
            }
        }
        WARN("WorldInputUI: unsupported game executable; using existing window hooks.");
        return nullptr;
    }

    bool AnyBlockingState(const std::uint8_t* machine, std::uint16_t player)
    {
        const auto count = Read<std::int32_t>(machine + 0x11C);
        const auto* states = Read<const std::uint8_t* const*>(machine + 0x120);
        if (count < 0 || count > 4096 || (count && !states))
        {
            return false;
        }

        const auto primary_player = Read<std::uint16_t>(machine + 0x470);
        for (std::int32_t i = 0; i < count; ++i)
        {
            const auto* state = states[i];
            // DisableStatesBelow is bit 0. Disabled or removing states do not own input.
            if (state && (state[0x58] & 0x31) == 1)
            {
                const auto owner = state[0x5B];
                if (owner == 2 || (owner == 0 && player == primary_player) ||
                    (owner == 1 && player == Read<std::uint16_t>(state + 0x28)))
                {
                    return true;
                }
            }
        }
        return false;
    }

    bool HasBlockingStates(std::uint8_t* machine, std::uint16_t player)
    {
        auto* lock = reinterpret_cast<CRITICAL_SECTION*>(machine + 0x488);
        EnterCriticalSection(lock);
        __try
        {
            return AnyBlockingState(machine, player);
        }
        __finally
        {
            LeaveCriticalSection(lock);
        }
    }

    bool ReadUI(const Layout& layout)
    {
        using IsModal = bool (*)(void*, std::uint8_t);
        using GetPlayer = std::uint16_t (*)(void*, std::uint8_t);
        constexpr std::uint8_t keyboard_mouse = 0;
        __try
        {
            const auto* resources = Read<const std::uint8_t*>(
                reinterpret_cast<const std::uint8_t*>(base + layout.resources));
            auto* ui = resources ? Read<std::uint8_t*>(resources + 0x130) : nullptr;
            if (!ui || Read<std::uintptr_t>(ui + 8) != base + layout.ui_vtable || !ui[0x84])
            {
                return false;
            }

            if (reinterpret_cast<IsModal>(base + layout.is_modal)(ui + 8, keyboard_mouse))
            {
                return true;
            }

            auto* machine = Read<std::uint8_t*>(ui + 0x810);
            auto* players = Read<void*>(ui + 0x2DA8);
            return machine && players && HasBlockingStates(machine,
                reinterpret_cast<GetPlayer>(base + layout.get_player)(players, keyboard_mouse));
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }
}

bool WorldInputUI::IsBlocked()
{
    static const auto* layout = FindLayout();
    return layout && ReadUI(*layout);
}
