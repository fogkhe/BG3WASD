#include "ChangeRotationCursorPatch.hpp"

namespace
{
    // Both cursor cases return the address of a cursor ID with LEA RAX, [RIP + disp32].
    constexpr std::intptr_t displacement_offset = 3;
    constexpr std::intptr_t instruction_size = displacement_offset + sizeof(dku::Hook::Disp32);
}

ChangeRotationCursorPatch::ChangeRotationCursorPatch() :
    PatchHook(
        { search_pattern<"48 0F 44 C1 48 83 C4 60 5B C3 48 8D 05 ?? ?? ?? ?? 48 83 C4 60 5B C3 "
                         "83 FB 01 48 8D 0D ?? ?? ?? ?? 48 8D 05 ?? ?? ?? ?? 48 0F 44 C1 48 83 C4 60 "
                         "5B C3 83 FB 01">() },
        { 10 }, std::source_location::current().function_name())
{
    const auto system_cursor_case = AsAddress(
        search_pattern<"48 98 8B 8C 82 ?? ?? ?? ?? 48 03 CA FF E1 48 8D 05 ?? ?? ?? ?? "
                       "48 83 C4 60 5B C3 83 FB 01">());
    if (!system_cursor_case)
    {
        WARN("ChangeRotationCursorPatch: system cursor case not found.");
        found_all_addresses = false;
        return;
    }

    system_cursor_address = dku::Hook::GetDisp(system_cursor_case + 14, instruction_size);
}

void ChangeRotationCursorPatch::EnableSpecifically(intptr_t address_incl_offset)
{
    const auto displacement = static_cast<std::intptr_t>(system_cursor_address) -
                              (address_incl_offset + instruction_size);
    if (!std::in_range<dku::Hook::Disp32>(displacement))
    {
        WARN("ChangeRotationCursorPatch: system cursor address is out of range.");
        found_all_addresses = false;
        return;
    }

    const auto patch = static_cast<dku::Hook::Disp32>(displacement);
    handles.emplace_back(dku::Hook::AddASMPatch(address_incl_offset,
        { displacement_offset, instruction_size }, dku::Hook::unpacked_data{ &patch, sizeof(patch) }));
}
