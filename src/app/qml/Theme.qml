import QtQuick

QtObject {
    // Surface hierarchy (deep studio obsidian -> elevated slate)
    readonly property color bg: "#070A0F"
    readonly property color surface: "#0C1119"
    readonly property color card: "#111824"
    readonly property color cardElevated: "#182232"
    readonly property color cardHover: "#202D42"
    readonly property color border: "#243349"
    readonly property color borderSubtle: "#182334"

    // Typography
    readonly property color textPrimary: "#F1F5F9"
    readonly property color textSecondary: "#CBD5E1"
    readonly property color textMuted: "#7E8FA6"

    // Semantic accents
    readonly property color accent: "#38BDF8"
    readonly property color accentStrong: "#2563EB"
    readonly property color accentSoft: "#12293D"
    readonly property color success: "#10B981"
    readonly property color successSoft: "#0D2B23"
    readonly property color warning: "#F59E0B"
    readonly property color warningSoft: "#2C210E"
    readonly property color danger: "#F43F5E"
    readonly property color dangerSoft: "#33121C"

    // Radii
    readonly property int radiusCard: 14
    readonly property int radiusControl: 9
    readonly property int radiusPill: 999

    function categoryColor(cat) {
        switch (cat) {
        case "Core":      return "#38BDF8"
        case "Studio":    return "#10B981"
        case "Optics":    return "#F59E0B"
        case "FX":        return "#C084FC"
        case "Telemetry": return "#FB7185"
        default:          return "#818CF8"
        }
    }

    function categoryBg(cat) {
        switch (cat) {
        case "Core":      return "#10283B"
        case "Studio":    return "#0E2A22"
        case "Optics":    return "#2B210E"
        case "FX":        return "#271738"
        case "Telemetry": return "#331622"
        default:          return "#1B1E3D"
        }
    }
}
