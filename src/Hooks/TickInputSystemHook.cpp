#include "TickInputSystemHook.hpp"
#include "CommandId.hpp"
#include "InputFaker.hpp"
#include "Settings.hpp"
#include "State.hpp"
#include "TargetingCamera.hpp"
#include "WorldInputUI.hpp"

using enum CommandId;

void TickInputSystemHook::EnableSpecifically(intptr_t address_incl_offset)
{
    OriginalFunc = dku::Hook::write_call<5>(address_incl_offset, OverrideFunc);
}

char TickInputSystemHook::OverrideFunc(int64_t a1, float* a2)
{
    auto* state = State::GetSingleton();
    auto* settings = Settings::GetSingleton();

    const bool world_input_blocked = WorldInputUI::IsBlocked();
    const bool world_input_changed = state->is_world_input_blocked.exchange(world_input_blocked) !=
                                     world_input_blocked;
    if (world_input_changed)
    {
        state->is_camera_rotation_toggle_dirty = true;
        INFO("World UI input: {}.", world_input_blocked ? "blocked" : "restored");
    }

    const bool targeting = TargetingCamera::IsActive();
    const bool targeting_changed = state->is_targeting.exchange(targeting) != targeting;
    if (targeting_changed)
    {
        state->EnableInteractMoveBlocker(state->IsCharacterMovementMode());
        state->is_camera_rotation_toggle_dirty = true;
        state->is_camera_rotation_toggle_very_dirty = !targeting;
        INFO("Targeting camera: {}.", targeting ? "released for action" : "action ended");
    }

    state->UpdateBlockCancelActionStoppingMovementPatch();
    InputFaker::ProcessQueuedCommands();

    if (world_input_blocked || (targeting && targeting_changed))
    {
        if (world_input_changed || targeting_changed || state->IsRotating())
        {
            // The game can stop dispatching camera commands before the rotation-release hook runs.
            state->EnableCameraRotation(false);
            state->SetInternalCameraRotationState(false);
            state->OverrideCursor(false);
        }
        state->is_camera_rotation_toggle_dirty = false;
        state->is_camera_rotation_toggle_very_dirty = false;
    }
    else if (!targeting && (state->is_camera_rotation_toggle_dirty || state->is_camera_rotation_toggle_very_dirty))
    {
        if (state->IsCameraRotationToggled())
        {
            if (!state->IsRotating() || state->is_camera_rotation_toggle_very_dirty)
            {
                state->EnableCameraRotation(false);  // needed! otherwise can get stuck.
                state->EnableCameraRotation(true);
            }
        }
        else
        {
            // This logic is not perfect.
            // If you hold to rotate, with toggle off, and then the toggle flag gets dirty, camera rotation will stop.
            // Maybe we need to detect inside CameraRotationOn/Off whether it's real or fake input.
            // But CameraRotationOff is sometimes called twice or thrice.
            if (state->IsRotating() || state->is_camera_rotation_toggle_very_dirty)
            {
                state->EnableCameraRotation(false);
            }
        }

        state->is_camera_rotation_toggle_dirty = false;
        state->is_camera_rotation_toggle_very_dirty = false;
    }

    return OriginalFunc(a1, a2);
}
