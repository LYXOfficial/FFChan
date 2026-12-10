// Pure canvas-size math for the CodeShot page.
//
// The page owns the width/height text fields, the locked driver and the canvas
// hints; this module only clamps a side and fits the aspect-locked counterpart.
// Keeping the two mirrored branches out of the page is what keeps
// CodeShotPage.qml reviewable.

// Canvas sides are hard-clamped to 5120 px; 0 means "auto".
function maxSide() {
    return 5120
}

function clampSide(value) {
    const parsed = parseInt(value)
    const side = isNaN(parsed) ? 0 : parsed
    return Math.max(0, Math.min(maxSide(), side))
}

// Fit { width, height } for the side the user edited. "width" keeps the given
// width and derives the height; "height" is the mirror image. Both sides are
// clamped to maxSide(), with the other side re-fitted if the clamp bit.
// Returns null when the edited side is unusable or the natural card is unset.
function fitSide(side, driver, naturalWidth, naturalHeight) {
    if (!(naturalWidth > 0) || !(naturalHeight > 0))
        return null
    const edited = clampSide(side)
    if (edited <= 0)
        return null

    if (driver === "width") {
        let width = edited
        let height = Math.max(1, Math.round(width * naturalHeight / naturalWidth))
        if (height > maxSide()) {
            height = maxSide()
            width = Math.max(1, Math.round(maxSide() * naturalWidth / naturalHeight))
        }
        return { width: width, height: height }
    }

    let height = edited
    let width = Math.max(1, Math.round(height * naturalWidth / naturalHeight))
    if (width > maxSide()) {
        width = maxSide()
        height = Math.max(1, Math.round(maxSide() * naturalHeight / naturalWidth))
    }
    return { width: width, height: height }
}
