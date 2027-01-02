#pragma once
#include <optional>
#include <string_view>

namespace embedded_filament {
enum class ViewportPreference { Automatic, Coin3D, Filament };

inline std::optional<ViewportPreference> viewportPreference(std::string_view value)
{
    if (value=="auto") return ViewportPreference::Automatic;
    if (value=="coin") return ViewportPreference::Coin3D;
    if (value=="filament") return ViewportPreference::Filament;
    return std::nullopt;
}

// Forced Filament requests go through the ordinary guarded activation so
// a missing runtime or unsupported native platform reports its reason.
inline bool attemptFilament(ViewportPreference choice,bool nativePlatform,bool bridgePresent)
{
    if (choice==ViewportPreference::Coin3D) return false;
    if (choice==ViewportPreference::Filament) return true;
    return nativePlatform && bridgePresent;
}
}
