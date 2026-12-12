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
    onPaint: {
        const ctx = getContext("2d")
        ctx.reset()
        ctx.fillStyle = "#ffffff"
        ctx.fillRect(0, 0, width, height)
        const n = matrix.size
        if (n === 0)
            return
        const cell = width / (n + 8)
        ctx.fillStyle = "#000000"
        for (let y = 0; y < n; ++y)
            for (let x = 0; x < n; ++x)
                if (matrix.modules[y * n + x])
                    // whole pixels, overlapping by one, so no hairline gaps between modules
                    ctx.fillRect(Math.floor((x + 4) * cell), Math.floor((y + 4) * cell), Math.ceil(cell) + 1, Math.ceil(cell) + 1)
    }
}
