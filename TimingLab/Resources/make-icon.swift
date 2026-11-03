// Draws Timing Lab's placeholder icon (until it has artwork of its own), in
// the suite's style: a small timeline of clips, lit like Lyric Video Maker's
// bars (orchid to blue) on a dark, scanlined ground, with a playhead.
//
//     swift TimingLab/Resources/make-icon.swift
//
// Writes TimingLab/Resources/timingLABicon.png (the 1024 px artwork, full
// square: Windows and the installers) and timingLABicon-mac.png (the same in
// macOS's icon shape: an 824 px rounded square on a transparent 1024 px
// canvas, as Resources/Icons/make-icons.swift makes the other products').
import AppKit

let folder = URL(fileURLWithPath: FileManager.default.currentDirectoryPath)
    .appendingPathComponent("TimingLab/Resources")

func context(_ size: Int) -> CGContext {
    let c = CGContext(data: nil, width: size, height: size, bitsPerComponent: 8, bytesPerRow: 0,
                      space: CGColorSpace(name: CGColorSpace.sRGB)!,
                      bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
    c.interpolationQuality = .high
    return c
}

func colour(_ hex: UInt32, _ alpha: CGFloat = 1) -> CGColor {
    CGColor(srgbRed: CGFloat((hex >> 16) & 0xff) / 255, green: CGFloat((hex >> 8) & 0xff) / 255,
            blue: CGFloat(hex & 0xff) / 255, alpha: alpha)
}

func artwork() -> CGImage {
    let size = 1024
    let c = context(size)
    // Ground. (Core Graphics' y axis points up.)
    c.setFillColor(colour(0x141416))
    c.fill(CGRect(x: 0, y: 0, width: size, height: size))

    // The lit colours of Lyric Video Maker's icon: orchid at the top, violet,
    // then blue at the bottom.
    let space = CGColorSpace(name: CGColorSpace.sRGB)!
    let lit = CGGradient(colorsSpace: space,
                         colors: [colour(0xC46FD6), colour(0x8D69C3), colour(0x4D58B3), colour(0x2B4A9E)] as CFArray,
                         locations: [0, 0.38, 0.72, 1])!

    // Three layers of clips: rounded bars, as on Timing Lab's timeline.
    struct Clip { let x: CGFloat; let width: CGFloat }
    let rows: [(y: CGFloat, clips: [Clip])] = [
        (580, [Clip(x: 150, width: 250), Clip(x: 420, width: 180), Clip(x: 620, width: 254)]),
        (400, [Clip(x: 150, width: 380), Clip(x: 550, width: 324)]),
        (220, [Clip(x: 150, width: 140), Clip(x: 310, width: 300), Clip(x: 630, width: 244)]),
    ]
    let barHeight: CGFloat = 118
    for row in rows {
        for clip in row.clips {
            let rect = CGRect(x: clip.x, y: row.y, width: clip.width, height: barHeight)
            let path = CGPath(roundedRect: rect, cornerWidth: 30, cornerHeight: 30, transform: nil)
            // A soft glow under each clip.
            c.saveGState()
            c.setShadow(offset: .zero, blur: 46, color: colour(0x9D63D0, 0.55))
            c.addPath(path)
            c.setFillColor(colour(0x8D69C3))
            c.fillPath()
            c.restoreGState()
            // The lit body, top to bottom.
            c.saveGState()
            c.addPath(path)
            c.clip()
            c.drawLinearGradient(lit, start: CGPoint(x: 0, y: rect.maxY), end: CGPoint(x: 0, y: rect.minY), options: [])
            c.restoreGState()
            // A thin magenta rim on the right, as the icon's bars have.
            c.saveGState()
            c.addPath(path)
            c.setStrokeColor(colour(0xC23A9C, 0.55))
            c.setLineWidth(4)
            c.strokePath()
            c.restoreGState()
        }
    }

    // The ruler's ticks along the top.
    c.setFillColor(colour(0x8D69C3, 0.75))
    for i in 0...18 {
        let x = 150 + CGFloat(i) * 40.2
        let tall: CGFloat = i % 4 == 0 ? 46 : 24
        c.fill(CGRect(x: x - 3, y: 742, width: 6, height: tall))
    }

    // The playhead: a bright line through the layers, with its marker.
    c.saveGState()
    c.setShadow(offset: .zero, blur: 30, color: colour(0xFF8FB1, 0.8))
    c.setFillColor(colour(0xFFD3E2))
    c.fill(CGRect(x: 559, y: 166, width: 10, height: 600))
    let marker = CGMutablePath()
    marker.move(to: CGPoint(x: 534, y: 810))
    marker.addLine(to: CGPoint(x: 594, y: 810))
    marker.addLine(to: CGPoint(x: 564, y: 762))
    marker.closeSubpath()
    c.addPath(marker)
    c.fillPath()
    c.restoreGState()

    // Scanlines over everything, as on the suite's icons.
    c.setFillColor(colour(0x000000, 0.22))
    var y: CGFloat = 0
    while y < CGFloat(size) {
        c.fill(CGRect(x: 0, y: y, width: CGFloat(size), height: 3))
        y += 9
    }
    return c.makeImage()!
}

func macIcon(_ art: CGImage) -> CGImage {
    let c = context(1024)
    let body = CGRect(x: 100, y: 100, width: 824, height: 824)
    c.addPath(CGPath(roundedRect: body, cornerWidth: 185.4, cornerHeight: 185.4, transform: nil))
    c.clip()
    c.draw(art, in: body)
    return c.makeImage()!
}

func write(_ image: CGImage, _ name: String) {
    let data = NSBitmapImageRep(cgImage: image).representation(using: .png, properties: [:])!
    try! data.write(to: folder.appendingPathComponent(name))
    print("wrote", name)
}

let art = artwork()
write(art, "timingLABicon.png")
write(macIcon(art), "timingLABicon-mac.png")
