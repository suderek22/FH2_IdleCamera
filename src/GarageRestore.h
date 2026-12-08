#pragma once

namespace idle_camera {

enum class GarageRestore { Released, AlreadyRestored, RestoreDriving };

inline GarageRestore ClassifyGarageRestore(bool sceneReleased, bool sameViewAndDirector,
                                           bool previousDrivingCamera, bool cinematicCamera) {
    if (sceneReleased || !sameViewAndDirector) return GarageRestore::Released;
    if (previousDrivingCamera) return GarageRestore::AlreadyRestored;
    return cinematicCamera ? GarageRestore::RestoreDriving : GarageRestore::Released;
}

} // namespace idle_camera
