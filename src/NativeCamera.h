#pragma once

#include "OrbitSession.h"
#include "IdleDetector.h"
#include "NativeGarage.h"

#include <cstddef>
#include <cstdint>

namespace idle_camera {

class NativeCamera {
public:
    bool Configure(unsigned char* base);
    bool ConfigureGarage(unsigned char* base) { return garage_.Configure(base); }
    void RefreshGarage() { garage_.Refresh(); }
    bool PrepareGarage(std::uintptr_t car) { return garage_.Prepare(car); }
    bool GarageFaulted() const { return garage_.Faulted(); }
    const char* GarageStage() const { return garage_.Stage(); }
    const char* GarageError() const { return garage_.Error(); }
    int GarageLoadState() const { return garage_.LoadState(); }
    float GarageDuration() const { return garage_.Duration(); }
    std::uint64_t GarageLoops() const { return garage_.CompletedLoops(); }
    int GarageRestoreGroup() const { return garageRestoreGroup_; }
    std::uintptr_t GarageRestoreCameraTable() const { return garageRestoreCameraTable_; }
    int StartCameraGroup() const { return startCameraGroup_; }
    std::uintptr_t StartCameraTable() const { return startCameraTable_; }
    void SetGarageMode(bool value) { garageMode_ = value; }
    bool GarageMode() const { return garageMode_; }
    bool FreeRoam(std::uintptr_t car, int* context);
    bool ReadPlayerSample(Sample* sample);
    bool Start();
    bool Update();
    bool Owns();
    RestoreResult Stop();
    bool HasLease() const { return haveSaved_; }
    std::size_t ActiveShotIndex() const { return saved_.orbitIndex; }
    unsigned char ActiveShotLabel() const { return label_; }
    const char* Error() const { return error_; }
    const char* GateReason() const { return gateReason_; }
    bool GateFaulted() const { return gateFaulted_; }

private:
    struct Snapshot {
        std::uintptr_t view = 0;
        std::uintptr_t director = 0;
        std::uintptr_t relative = 0;
        std::uintptr_t active = 0;
        int group = -1;
        double selection = 0;
        std::size_t orbitIndex = 0;
    };

    bool CaptureUnsafe(Snapshot* snapshot);
    bool FreeRoamUnsafe(std::uintptr_t car, int* context);
    bool StartUnsafe();
    bool UpdateUnsafe();
    bool SelectUnsafe(unsigned char label);
    bool ReadPlayerSampleUnsafe(Sample* sample);
    RestoreResult StopUnsafe();
    bool SameLease(const Snapshot& snapshot) const;
    std::uintptr_t PrimaryViewUnsafe();
    bool LeaseCurrentUnsafe();
    int Group(std::uintptr_t director);
    bool Fail(const char* error) { error_ = error; return false; }

    unsigned char* base_ = nullptr;
    const char* error_ = "native backend not configured";
    Snapshot saved_;
    bool haveSaved_ = false;
    const char* gateReason_ = "native lifecycle not seen";
    bool gateFaulted_ = false;
    unsigned char label_ = 17;
    std::uint64_t selectedAt_ = 0;
    NativeGarage garage_;
    bool garageMode_ = false;
    int garageRestoreGroup_ = -1;
    std::uintptr_t garageRestoreCameraTable_ = 0;
    int startCameraGroup_ = -1;
    std::uintptr_t startCameraTable_ = 0;
};

} // namespace idle_camera
