#pragma once

#include "Hooks/Base/PatchHook.hpp"

// Caller: UpdateCursor
// Target: Line that gets the rotation cursor.
// Thread: GameThread
// Called when: camera rotation is active.
// Purpose: Change the rotation cursor from the usual icon to the system cursor,
//          which we overrode with a crosshair in SDL_CreateSystemCursorHook.
class ChangeRotationCursorPatch : public PatchHook
{
public:
    ChangeRotationCursorPatch();
    void EnableSpecifically(intptr_t address_incl_offset) override;

    static ChangeRotationCursorPatch& Get()
    {
        static ChangeRotationCursorPatch instance;
        return instance;
    }

private:
    std::uintptr_t system_cursor_address = 0;
};
