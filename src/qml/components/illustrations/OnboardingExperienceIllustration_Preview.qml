import QtQuick
import Drift

Item {
    implicitWidth: row.implicitWidth + Theme.spacingXl * 2
    implicitHeight: row.implicitHeight + Theme.spacingXl * 2

    Row {
        id: row

        anchors.centerIn: parent
        spacing: Theme.spacingXl

        OnboardingExperienceIllustration {
            id: art
        }

        OnboardingExperienceIllustration {
            width: art.implicitWidth * 2
            height: art.implicitHeight * 2
        }
    }
}
