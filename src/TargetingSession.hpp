#pragma once

#include <cstdint>

struct TargetingObservation
{
    std::int64_t character = 0;
    std::uint32_t time = 0;
    bool selecting = false;
    bool executing = false;
};

class TargetingSession
{
public:
    static constexpr bool IsExplicitPreview(bool previewing, bool limited, std::uint32_t flags)
    {
        return previewing && !limited && (flags & 4) == 0;
    }

    bool Update(const TargetingObservation& observation, std::int64_t character, std::uint32_t now)
    {
        constexpr std::uint32_t observation_timeout = 250;
        constexpr std::uint32_t action_transition_grace = 180;
        if (!character || observation.character != character || now - observation.time > observation_timeout)
        {
            owner = 0;
            return false;
        }

        if (observation.selecting || (observation.executing && owner == character))
        {
            owner = character;
            last_active = observation.time;
        }
        else if (owner != character || now - last_active >= action_transition_grace)
        {
            owner = 0;
        }

        return owner != 0;
    }

private:
    std::int64_t owner = 0;
    std::uint32_t last_active = 0;
};
