#pragma once

namespace idle_camera {

enum class GarageRebind { Keep, AdoptUnloaded, WaitForLoad, Reload, Reject };

inline GarageRebind ClassifyGarageRebind(bool refreshRequired, int state,
                                          bool ownedResource, bool sceneStopped) {
    if (!refreshRequired) return GarageRebind::Keep;
    if (state == 0) return GarageRebind::AdoptUnloaded;
    if (state >= 1 && state <= 3) return GarageRebind::WaitForLoad;
    if (state == 4 && ownedResource && sceneStopped) return GarageRebind::Reload;
    return GarageRebind::Reject;
}

class GaragePreparation {
public:
    bool Begin(bool eligible, bool active) {
        if (!eligible) {
            pending_ = false;
            return false;
        }
        if (active || pending_) return false;
        pending_ = true;
        return true;
    }

    void Reset() { pending_ = false; }

private:
    bool pending_ = false;
};

} // namespace idle_camera
