// Export option assembly for the Pictures page.
//
// Every function takes the page object as its first argument; `with (page)` keeps
// the moved bodies identical to the original inline methods (see PicturesViewMath.js).

function currentFormat(page) {
    with (page) {
        return formatModel[formatIndex] || "png"
    }
}

function supportsAnimatedFormat(page) {
    with (page) {
        const f = currentFormat()
        return f === "gif" || f === "webp"
    }
}

function isNonAlphaFormat(page) {
    with (page) {
        const f = currentFormat()
        return f === "jpg" || f === "jpeg" || f === "jfif" || f === "bmp" || f === "ppm"
               || (f === "gif" && !gifReserveTransparent)
               || (f === "png" && pngColorMode === "rgb24")
    }
}

function buildOptions(page) {
    with (page) {
        const opts = {
            inputPath: inputPath,
            outputPath: outputPath,
            format: currentFormat(),
            quality: Math.round(qualitySlider.value),
            scaleMode: batchMode ? (batchScaleMode === "original" ? "exact" : batchScaleMode) : "exact",
            scalePercent: batchScalePercent,
            maxLongEdge: batchMaxLongEdge,
            // Only resize on export if user explicitly edited output size; otherwise export exact cropped dimensions!
            width: (!batchMode && userEditedExportSize) ? (parseInt(widthField.text) || 0) : 0,
            height: (!batchMode && userEditedExportSize) ? (parseInt(heightField.text) || 0) : 0,
            scaleAlgo: selectedScaleAlgoId(),
            cropEnabled: batchMode ? false : cropEnabled,
            cropX: cropX,
            cropY: cropY,
            cropW: cropW,
            cropH: cropH,
            cropAngle: cropAngle,
            editingCropOverlay: !batchMode && !compareSideBySide && cropEnabled && inspectorTab === 1 && showCropFrame,
            rotateDeg: rotateDeg,
            flipH: flipH,
            flipV: flipV,
            cornerRadius: cornerRadius,
            rotateScale: rotateScale,
            rotateCropOverflow: rotateCropOverflow,
            rotateAlgo: rotateAlgo,
            cornerFollowRotation: cornerFollowRotation,
            mattingMode: batchMode ? "none" : mattingMode,
            useRegionBox: batchMode ? false : useRegionBox,
            ignoreStrokes: batchMode,
            regionX: regionX,
            regionY: regionY,
            regionW: regionW,
            regionH: regionH,
            showPptOverlay: !batchMode && showPptOverlay && inspectorTab === 2,
            autoBorderColor: !userPickedKeyColorInPpt,
            keyColor: keyColor.toString(),
            mattingTolerance: mattingTolerance,
            mattingFeather: mattingFeather,
            alphaFillMode: alphaFillMode,
            alphaFillColor: alphaFillColor.toString(),
            // The FFmpeg conversion path needs to know whether it must flatten
            // transparency onto the chosen background before encoding.
            flattenAlpha: isNonAlphaFormat() && outputMayHaveTransparency,
            filterPreset: filterPreset,
            blurRadius: blurRadius,
            blurAlgo: blurAlgo,
            sharpen: sharpen,
            tintColor: tintColor.toString(),
            tintStrength: tintStrength,
            vignette: vignette,
            brightness: brightness,
            contrast: contrast,
            saturation: saturation,
            hueShift: hueShift,
            icoSizes: icoSizesList,
            exportAnimated: imageServiceRef.isAnimated && supportsAnimatedFormat() && exportAnimated,
            selectedFrame: imageServiceRef.currentFrame,
            gifStatsMode: gifStatsMode,
            gifMaxColors: gifMaxColors,
            gifDither: gifDither,
            gifBayerScale: gifBayerScale,
            gifReserveTransparent: gifReserveTransparent,
            gifLoop: gifLoop,
            pngCompression: pngCompression,
            pngColorMode: pngColorMode,
            webpLossless: webpLossless,
            webpMethod: webpMethod,
            jpgSubsampling: jpgSubsampling,
            jpgProgressive: jpgProgressive,
            stripMetadata: exifWritable && exifMode === "clear",
            exifMode: exifWritable ? exifMode : "preserve",
            exifFields: (exifWritable && exifMode === "edit") ? buildExifFieldsMap() : ({}),
            losslessCopy: losslessCopyStream && canLosslessCopyStream,
            avifSpeed: avifSpeed,
            avifBitDepth: avifBitDepth,
            heicPreset: heicPreset,
            heicBitDepth: heicBitDepth,
            tiffCompression: tiffCompression,
            tgaRle: tgaRle,
            jp2Lossless: jp2Lossless,
            exrCompression: exrCompression
        }
        if (opts.losslessCopy) {
            opts.width = 0
            opts.height = 0
            opts.scaleMode = "exact"
            opts.cropEnabled = false
            opts.cropAngle = 0
            opts.editingCropOverlay = false
            opts.rotateDeg = 0
            opts.flipH = false
            opts.flipV = false
            opts.cornerRadius = 0
            opts.rotateScale = false
            opts.rotateCropOverflow = true
            opts.mattingMode = "none"
            opts.useRegionBox = false
            opts.ignoreStrokes = true
            opts.showPptOverlay = false
            opts.filterPreset = "none"
            opts.blurRadius = 0
            opts.sharpen = 0
            opts.tintStrength = 0
            opts.vignette = 0
            opts.brightness = 0
            opts.contrast = 0
            opts.saturation = 0
            opts.hueShift = 0
            opts.exportAnimated = false
        } else if (imageServiceRef.largeSource) {
            // Large sources only support ±90°/180° quarter-turns and H/V flips;
            // all other edit parameters stay off so preview and FFmpeg agree.
            opts.cropEnabled = false
            opts.cropAngle = 0
            opts.editingCropOverlay = false
            opts.rotateDeg = effectiveWholeRotateDeg()
            // Keep opts.flipH and opts.flipV!
            opts.cornerRadius = 0
            opts.rotateScale = false
            opts.rotateCropOverflow = true
            opts.rotateAlgo = "supersample"
            opts.mattingMode = "none"
            opts.useRegionBox = false
            opts.ignoreStrokes = true
            opts.showPptOverlay = false
            opts.alphaFillMode = "color"
            opts.filterPreset = "none"
            opts.blurRadius = 0
            opts.blurAlgo = "gaussian"
            opts.sharpen = 0
            opts.tintStrength = 0
            opts.vignette = 0
            opts.brightness = 0
            opts.contrast = 0
            opts.saturation = 0
            opts.hueShift = 0
            opts.exportAnimated = false
        }
        return opts
    }
}

function exportCommand(page) {
    with (page) {
        if (batchMode || inputPath.length === 0 || outputPath.length === 0) return ""
        return imageServiceRef.previewExportCommand(buildOptions())
    }
}

function buildBatchOptions(page, srcPath, dstPath) {
    with (page) {
        let opts = buildOptions()
        opts.inputPath = srcPath
        opts.outputPath = dstPath
        opts.exportAnimated = supportsAnimatedFormat() && exportAnimated
        opts.selectedFrame = 0
        opts.ignoreStrokes = true
        return opts
    }
}

function enqueueImageExport(page, title, srcPath, dstPath, opts) {
    with (page) {
        if (opts && opts.losslessCopy === true) {
            taskQueueRef.enqueueImageTask(title, srcPath, dstPath, opts)
            return
        }
        const large = imageServiceRef.isLargeImage(srcPath)
                      || (srcPath === inputPath && imageServiceRef.largeSource)
        const outFmt = String((opts && opts.format) || currentFormat()).toLowerCase()
        const outSupportsExif = ["jpg", "jpeg", "jfif", "png", "webp", "tif", "tiff", "heic"].indexOf(outFmt) !== -1
        if (large && !outSupportsExif) {
            const args = imageServiceRef.largeExportArguments(opts)
            if (args.length > 0) {
                taskQueueRef.enqueueImageFfmpegTask(title, srcPath, dstPath, args)
                return
            }
        }
        taskQueueRef.enqueueImageTask(title, srcPath, dstPath, opts)
    }
}
