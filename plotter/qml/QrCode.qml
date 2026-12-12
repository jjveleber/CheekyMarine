import QtQuick
import CheekyMarine

// A QR code of `text`: dark modules on white with a 4-module quiet zone, in every palette (a phone camera
// needs the contrast). Square; set width.
Canvas {
    id: qr
    property string text: ""
    readonly property var matrix: QrCodes.matrix(text)
    readonly property int modules: matrix.size // modules per side, without the quiet zone
    height: width
    onMatrixChanged: requestPaint()
    onWidthChanged: requestPaint()
    // The pixel edge before module i (quiet zone included), rounded, so every module is a whole number of
    // pixels and neighbors share an edge: no overlap, no gap, at most 1 px off scale.
    function edge(i) { return Math.round((i + 4) * width / (matrix.size + 8)) }
    onPaint: {
        const ctx = getContext("2d")
        ctx.reset()
        ctx.fillStyle = "#ffffff"
        ctx.fillRect(0, 0, width, height)
        const n = matrix.size
        if (n === 0)
            return
        ctx.fillStyle = "#000000"
        for (let y = 0; y < n; ++y)
            for (let x = 0; x < n; ++x)
                if (matrix.modules[y * n + x])
                    ctx.fillRect(edge(x), edge(y), edge(x + 1) - edge(x), edge(y + 1) - edge(y))
    }
}
