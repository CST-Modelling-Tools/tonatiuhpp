cmake_minimum_required(VERSION 3.28)

# Project name and version
set(ProjectName TonatiuhppLibraries)
set(ProjectVersion "${CMAKE_PROJECT_VERSION}")
project(${ProjectName} VERSION ${ProjectVersion})

# Set the C++ standard
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED True)

# Header files
set(HEADERS 
    TonatiuhLibraries.h 
    auxiliary/tiny_obj_loader.h 
    auxiliary/Trace.h 
    DistMesh/PolygonMesh.h 
    DistMesh/constants.h 
    DistMesh/delaunator.h 
    DistMesh/distance_function.h 
    DistMesh/distmesh.h 
    DistMesh/functional.h 
    DistMesh/helper.h 
    DistMesh/triangulation.h 
    DistMesh/utils.h 
    math/1D/Grid.h 
    math/1D/Interval.h 
    math/1D/IntervalPeriodic.h 
    math/2D/Box2D.h 
    math/2D/Interpolation2D.h 
    math/2D/Matrix2D.h
    math/2D/vec2d.h
    math/2D/vec2i.h
    math/3D/Box3D.h
    math/3D/Matrix4x4.h
    math/3D/Ray.h
    math/3D/Transform.h
    math/3D/Transform3D.h
    math/3D/vec3d.h
    math/gcf.h
    geometry/DifferentialGeometry.h
    geometry/ProfileGeometry.h
    geometry/SurfaceGeometry.h
    geometry/MeshTriangle.h
    geometry/MeshBvh.h
    geometry/TriangleMeshGeometry.h
    optics/MaterialInteraction.h
    optics/OpticalMaterial.h
    random/RussianRoulette.h
    optics/AtmosphericTransmission.h
    optics/SolarDistribution.h
    random/Random.h
    random/StandardRandom.h
    simulation/ScientificLayout.h
    project/PhotonFileWriter.h
    project/PhotonDataAppend.h
    project/PhotonFileOptions.h
    project/NativeProjectEditor.h
    project/ProjectDocument.h
    project/ScientificProjectReader.h
    simulation/ScientificDocument.h
    simulation/ScientificWorld.h
    simulation/PreparedScene.h
    simulation/ScientificRayTracer.h
    simulation/ScientificTraceExecutor.h
    simulation/SurfacePowerCounts.h
    simulation/RayEnergyBudget.h
    simulation/RayHistoryTermination.h
    tracking/ArmatureJoint.h
    tracking/TrackerSolvers.h
    sun/PreparedSunAperture.h
    sun/sunpos.h
)

# Source files
set(SOURCES 
    auxiliary/Trace.cpp
    auxiliary/tiny_obj_loader.cpp
    DistMesh/PolygonMesh.cpp
    DistMesh/distance_function.cpp
    DistMesh/distmesh.cpp
    DistMesh/functional.cpp
    DistMesh/triangulation.cpp
    DistMesh/utils.cpp
    math/1D/Grid.cpp
    math/1D/Interval.cpp
    math/1D/IntervalPeriodic.cpp
    math/2D/Box2D.cpp
    math/2D/vec2d.cpp
    math/2D/vec2i.cpp
    math/3D/Box3D.cpp
    math/3D/Matrix4x4.cpp
    math/3D/Transform.cpp
    math/3D/Transform3D.cpp
    math/3D/vec3d.cpp
    math/gcf.cpp
    geometry/DifferentialGeometry.cpp
    geometry/ProfileGeometry.cpp
    geometry/SurfaceGeometry.cpp
    geometry/MeshTriangle.cpp
    geometry/MeshBvh.cpp
    geometry/TriangleMeshGeometry.cpp
    optics/OpticalMaterial.cpp
    optics/AtmosphericTransmission.cpp
    optics/SolarDistribution.cpp
    tracking/ArmatureJoint.cpp
    tracking/TrackerSolvers.cpp
    random/StandardRandom.cpp
    simulation/ScientificLayout.cpp
    project/PhotonFileWriter.cpp
    project/NativeProjectEditor.cpp
    project/ProjectDocument.cpp
    project/ScientificProjectReader.cpp
    simulation/ScientificDocument.cpp
    simulation/PreparedScene.cpp
    simulation/ScientificRayTracer.cpp
    simulation/ScientificTraceExecutor.cpp
    sun/PreparedSunAperture.cpp
    sun/sunpos.cpp
)

# Define library target
add_library(${ProjectName} SHARED ${SOURCES} ${HEADERS})
# The permanent CMake target name is the on-disk shared-library name.

# Include directories for the target
target_include_directories(${ProjectName} 
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/..
)

# Numerical/solar support; historical Coin fields are owned by the kernel.
target_link_libraries(${ProjectName}
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Eigen3::Eigen
)

# Add compile definitions if necessary
target_compile_definitions(${PROJECT_NAME} PRIVATE TONATIUH_LIBRARIES_EXPORT)

# Add install rules for all targets
install(TARGETS ${ProjectName}
    RUNTIME DESTINATION "${GLOBAL_INSTALL_BIN_DIR}"
    LIBRARY DESTINATION "${GLOBAL_INSTALL_BIN_DIR}"
    ARCHIVE DESTINATION "${GLOBAL_INSTALL_BIN_DIR}"
)
