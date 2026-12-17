import AppKit
import CoreGraphics
import Foundation

// Deterministic CoreGraphics generator for JetKVM Command Center's macOS squircle AppIcon.iconset.
let outPath = CommandLine.arguments.count > 1 ? CommandLine.arguments[1] : ".build/AppIcon.iconset"
let outURL = URL(fileURLWithPath: outPath)
try FileManager.default.createDirectory(at: outURL, withIntermediateDirectories: true)

func renderIcon(px: Int) -> Data? {
    let rep = NSBitmapImageRep(
        bitmapDataPlanes: nil,
        pixelsWide: px,
        pixelsHigh: px,
        bitsPerSample: 8,
        samplesPerPixel: 4,
        hasAlpha: true,
        isPlanar: false,
        colorSpaceName: .deviceRGB,
        bytesPerRow: 0,
        bitsPerPixel: 0
    )!
    NSGraphicsContext.saveGraphicsState()
    let nsCtx = NSGraphicsContext(bitmapImageRep: rep)!
    NSGraphicsContext.current = nsCtx
    let cg = nsCtx.cgContext
    let s = CGFloat(px) / 1024.0
    cg.scaleBy(x: s, y: s)

    // macOS Sequoia 824x824 squircle inset at (100, 100)
    let outer = CGRect(x: 100, y: 100, width: 824, height: 824)
    let outerPath = NSBezierPath(roundedRect: outer, xRadius: 185, yRadius: 185)
    outerPath.addClip()

    let cs = CGColorSpaceCreateDeviceRGB()
    let bgGrad = CGGradient(
        colorsSpace: cs,
        colors: [
            CGColor(red: 0.09, green: 0.11, blue: 0.16, alpha: 1.0),
            CGColor(red: 0.16, green: 0.20, blue: 0.28, alpha: 1.0)
        ] as CFArray,
        locations: [0.0, 1.0]
    )!
    cg.drawLinearGradient(bgGrad, start: CGPoint(x: 512, y: 100), end: CGPoint(x: 512, y: 924), options: [])

    // Subtle radial electric blue glow
    let glowGrad = CGGradient(
        colorsSpace: cs,
        colors: [
            CGColor(red: 0.17, green: 0.48, blue: 0.95, alpha: 0.34),
            CGColor(red: 0.17, green: 0.48, blue: 0.95, alpha: 0.0)
        ] as CFArray,
        locations: [0.0, 1.0]
    )!
    cg.drawRadialGradient(glowGrad, startCenter: CGPoint(x: 380, y: 620), startRadius: 20, endCenter: CGPoint(x: 420, y: 560), endRadius: 420, options: [])

    // Paired host display card (left)
    let hostRect = CGRect(x: 176, y: 332, width: 410, height: 360)
    let hostPath = NSBezierPath(roundedRect: hostRect, xRadius: 42, yRadius: 42)
    NSColor(calibratedRed: 0.06, green: 0.08, blue: 0.12, alpha: 0.95).setFill()
    hostPath.fill()
    NSColor(calibratedRed: 0.34, green: 0.64, blue: 1.0, alpha: 0.88).setStroke()
    hostPath.lineWidth = 14
    hostPath.stroke()

    // Terminal / screen bars inside host display
    NSColor(calibratedRed: 0.25, green: 0.56, blue: 0.98, alpha: 0.95).setFill()
    NSBezierPath(roundedRect: CGRect(x: 222, y: 604, width: 170, height: 26), xRadius: 13, yRadius: 13).fill()
    NSColor(calibratedWhite: 0.85, alpha: 0.72).setFill()
    NSBezierPath(roundedRect: CGRect(x: 222, y: 548, width: 288, height: 22), xRadius: 11, yRadius: 11).fill()
    NSColor(calibratedRed: 0.20, green: 0.82, blue: 0.48, alpha: 0.92).setFill()
    NSBezierPath(roundedRect: CGRect(x: 222, y: 494, width: 224, height: 22), xRadius: 11, yRadius: 11).fill()
    NSColor(calibratedWhite: 0.60, alpha: 0.48).setFill()
    NSBezierPath(roundedRect: CGRect(x: 222, y: 400, width: 318, height: 52), xRadius: 16, yRadius: 16).fill()

    // Paired physical JetKVM Mini 1:1 square enclosure (right)
    let miniRim = CGRect(x: 618, y: 364, width: 236, height: 296)
    let miniPath = NSBezierPath(roundedRect: miniRim, xRadius: 44, yRadius: 44)
    NSColor(calibratedRed: 0.24, green: 0.26, blue: 0.30, alpha: 1.0).setFill()
    miniPath.fill()
    let miniGlass = CGRect(x: 634, y: 380, width: 204, height: 264)
    let miniGlassPath = NSBezierPath(roundedRect: miniGlass, xRadius: 32, yRadius: 32)
    NSColor(calibratedRed: 0.03, green: 0.04, blue: 0.06, alpha: 1.0).setFill()
    miniGlassPath.fill()

    // JetKVM power badge inside Mini LCD
    let badgeRect = CGRect(x: 662, y: 564, width: 52, height: 52)
    NSColor(calibratedRed: 0.17, green: 0.47, blue: 0.93, alpha: 1.0).setFill()
    NSBezierPath(roundedRect: badgeRect, xRadius: 14, yRadius: 14).fill()
    NSColor.white.setStroke()
    let ring = NSBezierPath(ovalIn: CGRect(x: 675, y: 577, width: 26, height: 26))
    ring.lineWidth = 5.5
    ring.stroke()

    // Green USB / HDMI status pills on Mini LCD
    NSColor(calibratedWhite: 0.92, alpha: 0.92).setFill()
    NSBezierPath(roundedRect: CGRect(x: 662, y: 510, width: 146, height: 22), xRadius: 11, yRadius: 11).fill()
    NSColor(calibratedRed: 0.13, green: 0.77, blue: 0.37, alpha: 1.0).setFill()
    NSBezierPath(roundedRect: CGRect(x: 662, y: 454, width: 92, height: 18), xRadius: 9, yRadius: 9).fill()
    NSBezierPath(roundedRect: CGRect(x: 662, y: 418, width: 116, height: 18), xRadius: 9, yRadius: 9).fill()

    // Rim highlight border
    NSColor(calibratedWhite: 1.0, alpha: 0.18).setStroke()
    outerPath.lineWidth = 6
    outerPath.stroke()

    NSGraphicsContext.restoreGraphicsState()
    return rep.representation(using: .png, properties: [:])
}

let specs: [(String, Int)] = [
    ("icon_16x16.png", 16),
    ("icon_16x16@2x.png", 32),
    ("icon_32x32.png", 32),
    ("icon_32x32@2x.png", 64),
    ("icon_128x128.png", 128),
    ("icon_128x128@2x.png", 256),
    ("icon_256x256.png", 256),
    ("icon_256x256@2x.png", 512),
    ("icon_512x512.png", 512),
    ("icon_512x512@2x.png", 1024)
]

for (name, size) in specs {
    if let data = renderIcon(px: size) {
        try data.write(to: outURL.appendingPathComponent(name))
    }
}
