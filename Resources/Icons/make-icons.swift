// Makes the platform icon files from the 1024x1024 artwork in the repository
// root (lyricVSTicon.png, audioPLAYicon.png). Run again when the artwork changes:
//
//     swift Resources/Icons/make-icons.swift
//
// - Resources/Icons/<name>-mac.png: the artwork in macOS's icon shape (an
//   824 px rounded square centred on a transparent 1024 px canvas), which
//   CMake hands to JUCE for the apps' .icns. A full-bleed square is not a
//   macOS icon: the Dock shows it larger than its neighbours, and macOS 26
//   shrinks it into a grey tile.
// - installer/windows/<product>.ico: the full square artwork, for the
//   Windows installers (the apps' own .ico is made by JUCE from the artwork).
import AppKit

let root = URL(fileURLWithPath: FileManager.default.currentDirectoryPath)

func load(_ name: String) -> CGImage {
    let url = root.appendingPathComponent(name)
    guard let source = CGImageSourceCreateWithURL(url as CFURL, nil),
          let image = CGImageSourceCreateImageAtIndex(source, 0, nil) else { fatalError("cannot read \(url.path)") }
    return image
}

func context(_ size: Int) -> CGContext {
    let c = CGContext(data: nil, width: size, height: size, bitsPerComponent: 8, bytesPerRow: 0,
                      space: CGColorSpace(name: CGColorSpace.sRGB)!,
                      bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
    c.interpolationQuality = .high
    return c
}

func png(_ image: CGImage) -> Data {
    NSBitmapImageRep(cgImage: image).representation(using: .png, properties: [:])!
}

func macIcon(_ art: CGImage) -> CGImage {
    let c = context(1024)
    let body = CGRect(x: 100, y: 100, width: 824, height: 824)
    c.addPath(CGPath(roundedRect: body, cornerWidth: 185.4, cornerHeight: 185.4, transform: nil))
    c.clip()
    c.draw(art, in: body)
    return c.makeImage()!
}

func scaled(_ art: CGImage, _ size: Int) -> CGImage {
    let c = context(size)
    c.draw(art, in: CGRect(x: 0, y: 0, width: size, height: size))
    return c.makeImage()!
}

// One .ico image below 256 px: a 32-bit bitmap (bottom-up BGRA, then an
// empty 1-bit mask), which every tool that reads icons understands.
func bitmap(_ art: CGImage, _ size: Int) -> Data {
    let c = context(size)
    c.draw(art, in: CGRect(x: 0, y: 0, width: size, height: size))
    let pixels = c.data!.assumingMemoryBound(to: UInt8.self)
    var data = Data()
    func put<T: FixedWidthInteger>(_ value: T) { withUnsafeBytes(of: value.littleEndian) { data.append(contentsOf: $0) } }
    let maskRow = (size + 31) / 32 * 4
    put(UInt32(40)); put(Int32(size)); put(Int32(size * 2)); put(UInt16(1)); put(UInt16(32)); put(UInt32(0))
    put(UInt32(size * size * 4 + maskRow * size)); put(Int32(0)); put(Int32(0)); put(UInt32(0)); put(UInt32(0))
    for y in stride(from: size - 1, through: 0, by: -1) {
        for x in 0..<size {
            let p = pixels + y * c.bytesPerRow + x * 4
            data.append(contentsOf: [p[2], p[1], p[0], p[3]])
        }
    }
    data.append(Data(count: maskRow * size))
    return data
}

// An .ico: bitmaps up to 128 px and a PNG at 256 px.
func ico(_ art: CGImage) -> Data {
    let sizes = [16, 24, 32, 48, 64, 128, 256]
    let images = sizes.map { $0 == 256 ? png(scaled(art, $0)) : bitmap(art, $0) }
    var data = Data()
    func put<T: FixedWidthInteger>(_ value: T) { withUnsafeBytes(of: value.littleEndian) { data.append(contentsOf: $0) } }
    put(UInt16(0)); put(UInt16(1)); put(UInt16(sizes.count))
    var offset = 6 + 16 * sizes.count
    for (size, image) in zip(sizes, images) {
        put(UInt8(size == 256 ? 0 : size)); put(UInt8(size == 256 ? 0 : size)); put(UInt8(0)); put(UInt8(0))
        put(UInt16(1)); put(UInt16(32)); put(UInt32(image.count)); put(UInt32(offset))
        offset += image.count
    }
    images.forEach { data.append($0) }
    return data
}

for (artwork, product) in [("lyricVSTicon", "Lyric Video Maker"), ("audioPLAYicon", "Audio Playground")] {
    let art = load("\(artwork).png")
    try! png(macIcon(art)).write(to: root.appendingPathComponent("Resources/Icons/\(artwork)-mac.png"))
    try! ico(art).write(to: root.appendingPathComponent("installer/windows/\(product).ico"))
    print("made the icons for \(product)")
}
