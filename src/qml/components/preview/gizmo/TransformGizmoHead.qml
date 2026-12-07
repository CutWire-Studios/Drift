import QtQuick
import QtQuick.Shapes
import Drift

// Arrow head or scale square at the end of a gizmo handle.
Shape {
    id: head

    required property list<point> headPath
    required property color ink
    required property bool show

    visible: head.show
    preferredRendererType: Shape.CurveRenderer

    ShapePath {
        strokeColor: head.ink
        strokeWidth: Theme.c.transformGizmoHead.strokeWidth
        fillColor: head.ink
        joinStyle: ShapePath.RoundJoin
        PathPolyline { path: head.headPath }
    }
}
