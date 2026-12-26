// Where the iPhone Duo's fold and cameras are, for nx_fold.c.
//
// UIKit has it in Swift only (UIView.reservedRegions, iOS 27.1). Asked a few
// times a second by sdl_ios.m, since nothing says when it changes but the
// hinge, whose rate is the system's. On any other iPhone there are no such
// regions, and the safe area alone counts.
import UIKit

@_cdecl("NxFoldWatch_Read")
@MainActor
public func NxFoldWatch_Read(_ pointer: UnsafeMutableRawPointer) {
    let view = Unmanaged<UIView>.fromOpaque(pointer).takeUnretainedValue()
    let scale = view.contentScaleFactor
    let bounds = view.bounds
    var insets = view.safeAreaInsets
    var fold: CGRect?

    if #available(iOS 27.1, *) {
        // Only what is active: the fold divides nothing while open flat.
        fold = view.reservedRegions(kind: .division).first?.frame

        // The cameras: each takes from the edge it is next to.
        for region in view.reservedRegions(kind: .occlusion) {
            let f = region.frame.intersection(bounds)
            if f.isNull || f.isEmpty { continue }
            let toTop = f.maxY, toBottom = bounds.height - f.minY
            let toLeft = f.maxX, toRight = bounds.width - f.minX
            let least = min(toTop, toBottom, toLeft, toRight)
            // (One in the middle of the screen is no edge's.)
            if least > min(bounds.width, bounds.height) * 0.2 { continue }
            if least == toTop { insets.top = max(insets.top, toTop) }
            else if least == toBottom { insets.bottom = max(insets.bottom, toBottom) }
            else if least == toLeft { insets.left = max(insets.left, toLeft) }
            else { insets.right = max(insets.right, toRight) }
        }
    }

    if let f = fold {
        // A fold may be a line: a band of a few points keeps buttons off it.
        let band = f.width >= f.height ? f.insetBy(dx: 0, dy: min(0, (f.height - 12) / 2))
                                       : f.insetBy(dx: min(0, (f.width - 12) / 2), dy: 0)
        NxFold_Set(true, Float(band.minX * scale), Float(band.minY * scale),
                   Float(band.width * scale), Float(band.height * scale))
    } else {
        NxFold_Set(false, 0, 0, 0, 0)
    }
    NxFold_SetInsets(Float(insets.top * scale), Float(insets.bottom * scale),
                     Float(insets.left * scale), Float(insets.right * scale))
}
