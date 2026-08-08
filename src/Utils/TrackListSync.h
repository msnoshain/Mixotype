#pragma once
#include <vector>

class Track;

// UI helper shared by the panels that mirror the engine's track list
// (TrackPanel rows, MixerPanel strips). Reports whether a list of per-track
// UI items still matches the live track list — a mismatch in count or in any
// slot's id means the owning panel must rebuild its items.
template <typename Items, typename TrackIdFn, typename ItemIdFn>
inline bool trackListChanged(const std::vector<Track*>& tracks, const Items& items,
                             TrackIdFn&& getTrackId, ItemIdFn&& getItemId)
{
    if (tracks.size() != items.size())
        return true;
    for (size_t i = 0; i < tracks.size(); ++i)
        if (getTrackId(tracks[i]) != getItemId(items[i]))
            return true;
    return false;
}
