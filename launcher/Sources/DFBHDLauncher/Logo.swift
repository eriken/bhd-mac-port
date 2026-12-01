import SwiftUI

// The launcher's own logo: a sunset badge with a four-blade rotor that spins
// while the launcher is working. Also rendered into the app icon (--icon).
struct Logo: View {
    var size: CGFloat
    var spinning = false

    var body: some View {
        TimelineView(.animation(paused: !spinning)) { context in
            let angle = spinning ? context.date.timeIntervalSinceReferenceDate * 540 : 22
            Canvas { gc, box in
                draw(gc, box, angle: angle)
            }
        }
        .frame(width: size, height: size)
    }

    private func draw(_ gc: GraphicsContext, _ box: CGSize, angle: Double) {
        let s = min(box.width, box.height)
        let c = CGPoint(x: box.width / 2, y: box.height / 2)
        let badge = CGRect(x: c.x - s * 0.46, y: c.y - s * 0.46, width: s * 0.92, height: s * 0.92)

        // Sunset disc with a dark rim.
        gc.fill(Path(ellipseIn: badge.insetBy(dx: -s * 0.03, dy: -s * 0.03)), with: .color(Palette.night))
        gc.fill(Path(ellipseIn: badge), with: .linearGradient(
            Gradient(colors: [Palette.sun, Palette.ember, Palette.dusk]),
            startPoint: CGPoint(x: c.x, y: badge.minY), endPoint: CGPoint(x: c.x, y: badge.maxY)))

        // Desert horizon: two dune curves clipped to the disc.
        var clipped = gc
        clipped.clip(to: Path(ellipseIn: badge))
        var dunes = Path()
        dunes.move(to: CGPoint(x: badge.minX, y: c.y + s * 0.16))
        dunes.addQuadCurve(to: CGPoint(x: c.x + s * 0.05, y: c.y + s * 0.12),
                           control: CGPoint(x: c.x - s * 0.22, y: c.y + s * 0.02))
        dunes.addQuadCurve(to: CGPoint(x: badge.maxX, y: c.y + s * 0.18),
                           control: CGPoint(x: c.x + s * 0.3, y: c.y + s * 0.2))
        dunes.addLine(to: CGPoint(x: badge.maxX, y: badge.maxY))
        dunes.addLine(to: CGPoint(x: badge.minX, y: badge.maxY))
        dunes.closeSubpath()
        clipped.fill(dunes, with: .color(Palette.night.opacity(0.85)))

        // Rotor: four tapered blades around a hub, seen from above.
        var rotor = gc
        rotor.translateBy(x: c.x, y: c.y - s * 0.05)
        rotor.rotate(by: .degrees(angle))
        for i in 0..<4 {
            var blade = rotor
            blade.rotate(by: .degrees(Double(i) * 90))
            var p = Path()
            p.move(to: CGPoint(x: s * 0.05, y: -s * 0.04))
            p.addLine(to: CGPoint(x: s * 0.40, y: -s * 0.03))
            p.addQuadCurve(to: CGPoint(x: s * 0.40, y: s * 0.03), control: CGPoint(x: s * 0.44, y: 0))
            p.addLine(to: CGPoint(x: s * 0.05, y: s * 0.04))
            p.closeSubpath()
            blade.fill(p, with: .color(Palette.night))
        }
        let hub = CGRect(x: -s * 0.08, y: -s * 0.08, width: s * 0.16, height: s * 0.16)
        rotor.fill(Path(ellipseIn: hub), with: .color(Palette.night))
        rotor.fill(Path(ellipseIn: hub.insetBy(dx: s * 0.04, dy: s * 0.04)), with: .color(Palette.sun))
    }
}

// A small arc that spins; the system spinner doesn't fit the colours.
struct Spinner: View {
    var size: CGFloat = 16

    var body: some View {
        TimelineView(.animation) { context in
            let angle = context.date.timeIntervalSinceReferenceDate * 360
            Circle()
                .trim(from: 0.1, to: 0.8)
                .stroke(Palette.sun, style: StrokeStyle(lineWidth: size * 0.16, lineCap: .round))
                .rotationEffect(.degrees(angle))
        }
        .frame(width: size, height: size)
    }
}

enum Palette {
    static let night = Color(red: 0.07, green: 0.09, blue: 0.16)
    static let deep = Color(red: 0.11, green: 0.15, blue: 0.27)
    static let dusk = Color(red: 0.55, green: 0.16, blue: 0.22)
    static let ember = Color(red: 0.93, green: 0.36, blue: 0.13)
    static let sun = Color(red: 1.0, green: 0.78, blue: 0.29)
    static let sand = Color(red: 0.96, green: 0.88, blue: 0.72)
    static let good = Color(red: 0.42, green: 0.86, blue: 0.52)
    static let warn = Color(red: 1.0, green: 0.62, blue: 0.25)
}
