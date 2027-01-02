import QtQuick
import QtQuick.Window
import QtQuick3D

Window {
    id: root
    width: 1103
    height: 750
    title: "Tonatiuh++ | Isolated Qt Quick 3D experiment"
    property real orbit: 0
    property real elevation: -55
    property real zoom: 1.0
    property int selected: -1
    readonly property real span: fieldInstances.span

    function verifyPick() {
        // Test a representative index at its exact center from above.
        let i = Math.floor(fieldInstances.count / 2)
        let p = fieldInstances.center(i)
        let hit = view.rayPick(Qt.vector3d(p.x, p.y + 100, p.z),
                               Qt.vector3d(0, -1, 0))
        return hit.objectHit === mirrors && hit.instanceIndex === i
    }

    View3D {
        id: view
        anchors.fill: parent
        camera: camera
        environment: SceneEnvironment {
            backgroundMode: SceneEnvironment.Color
            clearColor: "#25354c"
            antialiasingMode: SceneEnvironment.NoAA
        }

        Node {
            eulerRotation.y: benchmark.running ? benchmark.angle : root.orbit
            Node {
                eulerRotation.x: root.elevation
                PerspectiveCamera {
                    id: camera
                    z: root.span * 1.4 * root.zoom
                    fieldOfView: 52
                    clipNear: 0.1
                    clipFar: root.span * 20
                }
            }
        }

        DirectionalLight {
            eulerRotation: Qt.vector3d(-45, -35, 0)
            brightness: 1.2
            ambientColor: "#333333"

            castsShadow: benchmark.shadows
            shadowMapFar: root.span * 3

            shadowMapQuality: Light.ShadowMapQualityVeryHigh
            shadowBias: 0.3
            softShadowQuality: Light.Hard
            shadowFactor: 90
            csmNumSplits: 3
            lockShadowmapTexels: true
        }

        Model {
            id: mirrors
            source: "#Rectangle"
            instancing: fieldInstances
            pickable: true
            castsShadows: true
            receivesShadows: true
            materials: DefaultMaterial {
                diffuseColor: "#88b4de"
                cullMode: Material.NoCulling
            }
        }
        Model {
            source: "#Rectangle"
            eulerRotation.x: -90
            scale: Qt.vector3d(root.span * 1.2 / 100, root.span * 1.2 / 100, 1)
            castsShadows: false
            receivesShadows: true
            materials: DefaultMaterial { diffuseColor: "#9b927c" }
        }

        // Separate selection marker; not part of the instanced table or timing workload.
        Model {
            visible: root.selected >= 0
            source: "#Rectangle"
            position: {
                let p = fieldInstances.center(root.selected)
                return Qt.vector3d(p.x, p.y + 0.05, p.z)
            }
            eulerRotation.x: -90 + 10 + 5 * (root.selected % 5)
            scale: Qt.vector3d(0.06, 0.0428, 1)
            castsShadows: false
            receivesShadows: false
            materials: DefaultMaterial {
                diffuseColor: "#ffcb49"
                lighting: DefaultMaterial.NoLighting
                cullMode: Material.NoCulling
            }
        }
    }

    MouseArea {
        anchors.fill: parent
        enabled: !benchmark.running
        property real startX
        property real startY
        property real savedOrbit
        property real savedElevation
        onPressed: function(mouse) {
            startX = mouse.x
            startY = mouse.y
            savedOrbit = root.orbit
            savedElevation = root.elevation
        }
        onPositionChanged: function(mouse) {
            if (pressed) {
                let dx = mouse.x - startX
                let dy = mouse.y - startY
                if (Math.abs(dx) + Math.abs(dy) > 3) {
                    root.orbit = savedOrbit - dx * 0.3
                    root.elevation = Math.max(-89, Math.min(-12, savedElevation - dy * 0.3))
                }
            }
        }
        onReleased: function(mouse) {
            if (Math.abs(mouse.x - startX) + Math.abs(mouse.y - startY) <= 3) {
                let hit = view.pick(mouse.x, mouse.y)
                root.selected = hit.objectHit === mirrors ? hit.instanceIndex : -1
            }
        }
        onWheel: function(wheel) {
            root.zoom = Math.max(0.12, Math.min(4, root.zoom * Math.pow(0.85, wheel.angleDelta.y / 120)))
        }
    }

    Rectangle {
        visible: !benchmark.running
        anchors { left: parent.left; top: parent.top; margins: 12 }
        width: info.implicitWidth + 24
        height: info.implicitHeight + 20
        color: "#e01b2839"
        radius: 5
        Text {
            id: info
            anchors.centerIn: parent
            color: "white"
            text: fieldInstances.count + " heliostats | shadows " + (benchmark.shadows ? "on" : "off")
                  + "\nDrag: orbit | wheel: zoom | click: select"
                  + "\n" + (root.selected < 0 ? "No selection" : "Selected H" + root.selected)
        }
    }
}
