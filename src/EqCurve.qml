import QtQuick

// The EQ's frequency response, 20 Hz to 20 kHz on a log scale, ±12 dB.
// `points` are dB values spaced evenly in log-frequency (Processing::curve).
Canvas {
    id: canvas
    property var points: []
    property real range: 12
    property color accent: theme.accent

    implicitHeight: 120
    onPointsChanged: requestPaint()
    onAccentChanged: requestPaint()
    onWidthChanged: requestPaint()

    function xFor(freq) { return Math.log(freq / 20) / Math.log(1000) * width }
    function yFor(db) { return height / 2 - db / range * (height / 2 - 6) }

    onPaint: {
        const ctx = getContext("2d")
        ctx.reset()

        // Decade and octave guides, with the 0 dB line a touch brighter.
        ctx.lineWidth = 1
        ctx.strokeStyle = Qt.rgba(1, 1, 1, 0.06)
        for (const f of [50, 100, 200, 500, 1000, 2000, 5000, 10000]) {
            const x = Math.round(xFor(f)) + 0.5
            ctx.beginPath(); ctx.moveTo(x, 0); ctx.lineTo(x, height); ctx.stroke()
        }
        for (const db of [-6, 6]) {
            const y = Math.round(yFor(db)) + 0.5
            ctx.beginPath(); ctx.moveTo(0, y); ctx.lineTo(width, y); ctx.stroke()
        }
        ctx.strokeStyle = Qt.rgba(1, 1, 1, 0.16)
        const zero = Math.round(yFor(0)) + 0.5
        ctx.beginPath(); ctx.moveTo(0, zero); ctx.lineTo(width, zero); ctx.stroke()

        ctx.fillStyle = Qt.rgba(1, 1, 1, 0.32)
        ctx.font = "10px '" + Style.family + "'"
        for (const [f, label] of [[100, "100"], [1000, "1k"], [10000, "10k"]])
            ctx.fillText(label, xFor(f) + 4, height - 4)

        if (!points || points.length < 2)
            return
        const step = width / (points.length - 1)

        ctx.beginPath()
        ctx.moveTo(0, zero)
        for (let i = 0; i < points.length; i++)
            ctx.lineTo(i * step, yFor(points[i]))
        ctx.lineTo(width, zero)
        ctx.closePath()
        const fill = ctx.createLinearGradient(0, 0, 0, height)
        fill.addColorStop(0, Qt.rgba(accent.r, accent.g, accent.b, 0.22))
        fill.addColorStop(0.5, Qt.rgba(accent.r, accent.g, accent.b, 0.05))
        fill.addColorStop(1, Qt.rgba(accent.r, accent.g, accent.b, 0.22))
        ctx.fillStyle = fill
        ctx.fill()

        ctx.beginPath()
        for (let i = 0; i < points.length; i++) {
            const y = yFor(points[i])
            if (i === 0) ctx.moveTo(0, y); else ctx.lineTo(i * step, y)
        }
        ctx.lineWidth = 2
        ctx.lineJoin = "round"
        ctx.strokeStyle = accent
        ctx.stroke()
    }
}
