#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float uBrightness;
    float uContrast;
    float uSaturation;
    float uFilterMode;
    float uBlur;
    float uSharpen;
    float uBlurMode;
    vec2 uTexelSize;
    vec2 uSrcTexSize;
    vec2 uTargetSize;
    vec2 uDispSize;
    float uScaleAlgo;
    float uResized;
    float uFxEnabled;
};

layout(binding = 1) uniform sampler2D source;

const float PI = 3.14159265359;

vec4 sampleTexel(vec2 texCoordPix, vec2 texSize) {
    vec2 clamped = clamp(texCoordPix, vec2(0.0), texSize - vec2(1.0));
    return texture(source, (clamped + 0.5) / texSize);
}

vec4 sampleUvClamped(vec2 uv, vec2 texSize) {
    vec2 halfTexel = 0.5 / texSize;
    return texture(source, clamp(uv, halfTexel, vec2(1.0) - halfTexel));
}

float kernelWeight(float x, int algo) {
    float ax = abs(x);
    if (ax >= 2.0) return 0.0;
    if (algo == 7) {
        // Lanczos-2 (sharp detail preservation, bounded 4x4 taps)
        if (ax < 1e-4) return 1.0;
        float px = PI * x;
        return (sin(px) * sin(px * 0.5)) / (0.5 * px * px);
    }
    if (algo == 6) {
        // Cubic B-spline (extra smooth, zero ringing)
        if (ax < 1.0) return (2.0 / 3.0) - ax * ax + 0.5 * ax * ax * ax;
        float t = 2.0 - ax;
        return (t * t * t) / 6.0;
    }
    // Bicubic Catmull-Rom (a = -0.5)
    if (ax < 1.0) return (1.5 * ax - 2.5) * ax * ax + 1.0;
    return ((-0.5 * ax + 2.5) * ax - 4.0) * ax + 2.0;
}

vec2 computeEffectiveSampleUv(vec2 uv, vec2 texSize, vec2 dispSize, vec2 targetGrid, int algo,
                              out vec2 outEffDest) {
    if (uResized > 0.5) {
        vec2 snapToTarget = step(targetGrid, dispSize);
        vec2 snappedTargetUv = (floor(uv * targetGrid) + 0.5) / targetGrid;
        outEffDest = mix(dispSize, targetGrid, snapToTarget);
        if (algo == 1 || algo == 2) {
            vec2 snapGrid = max(vec2(1.0), min(targetGrid, dispSize));
            vec2 fallbackSnap = (floor(uv * snapGrid) + 0.5) / snapGrid;
            return mix(fallbackSnap, snappedTargetUv, snapToTarget);
        }
        return mix(uv, snappedTargetUv, snapToTarget);
    }
    outEffDest = dispSize;
    if (algo == 1 || algo == 2) {
        vec2 snapGrid = max(vec2(1.0), min(texSize, dispSize));
        return (floor(uv * snapGrid) + 0.5) / snapGrid;
    }
    return uv;
}

vec4 sampleWithScaleAlgo(vec2 uv, vec2 texSize, vec2 dispSize, vec2 targetGrid, int algo,
                         out vec2 outSampleUv, out vec2 outEffDest) {
    outSampleUv = computeEffectiveSampleUv(uv, texSize, dispSize, targetGrid, algo, outEffDest);
    vec2 scaleDown = texSize / max(vec2(1.0), outEffDest);

    // 1 = neighbor, 2 = single_pixel (always 1 fetch, never hangs)
    if (algo == 1 || algo == 2) {
        return sampleTexel(floor(outSampleUv * texSize), texSize);
    }

    // 3 = box_average, 4 = area (strictly capped at 4x4 = 16 taps when downscaling)
    if (algo == 3 || algo == 4) {
        if (scaleDown.x <= 1.0 && scaleDown.y <= 1.0) {
            if (algo == 3) {
                return sampleTexel(floor(outSampleUv * texSize), texSize);
            }
            return sampleUvClamped(outSampleUv, texSize);
        }
        vec2 span = vec2(scaleDown.x > 1.0 ? scaleDown.x : 0.0,
                         scaleDown.y > 1.0 ? scaleDown.y : 0.0) / texSize;
        const float offs[4] = float[4](-0.375, -0.125, 0.125, 0.375);
        vec4 acc = vec4(0.0);
        for (int iy = 0; iy < 4; ++iy) {
            for (int ix = 0; ix < 4; ++ix) {
                acc += sampleUvClamped(outSampleUv + vec2(offs[ix], offs[iy]) * span, texSize);
            }
        }
        return acc * (1.0 / 16.0);
    }

    // 0 = bilinear (1 fetch normal, 4 fetches on steep downscale)
    if (algo == 0) {
        if (max(scaleDown.x, scaleDown.y) <= 2.0) {
            return sampleUvClamped(outSampleUv, texSize);
        }
        vec2 span = vec2(scaleDown.x > 2.0 ? scaleDown.x * 0.25 : 0.0,
                         scaleDown.y > 2.0 ? scaleDown.y * 0.25 : 0.0) / texSize;
        vec4 c00 = sampleUvClamped(outSampleUv + vec2(-span.x, -span.y), texSize);
        vec4 c10 = sampleUvClamped(outSampleUv + vec2( span.x, -span.y), texSize);
        vec4 c01 = sampleUvClamped(outSampleUv + vec2(-span.x,  span.y), texSize);
        vec4 c11 = sampleUvClamped(outSampleUv + vec2( span.x,  span.y), texSize);
        return (c00 + c10 + c01 + c11) * 0.25;
    }

    // 5 = bicubic, 6 = spline, 7 = lanczos (fixed 4x4 = 16 taps)
    vec2 downStride = max(vec2(1.0), min(vec2(8.0), scaleDown * 0.5));
    vec2 texPos = outSampleUv * texSize - 0.5;
    vec2 basePix = floor(texPos);
    vec2 f = texPos - basePix;

    float wx[4];
    float wy[4];
    for (int i = 0; i < 4; ++i) {
        float k = float(i - 1);
        wx[i] = kernelWeight(k - f.x, algo);
        wy[i] = kernelWeight(k - f.y, algo);
    }

    vec4 sum = vec4(0.0);
    float wSum = 0.0;
    for (int iy = 0; iy < 4; ++iy) {
        float ky = float(iy - 1);
        float wyVal = wy[iy];
        for (int ix = 0; ix < 4; ++ix) {
            float kx = float(ix - 1);
            float w = wx[ix] * wyVal;
            vec2 coord = basePix + (vec2(1.0) - downStride) * f + vec2(kx, ky) * downStride;
            sum += sampleTexel(coord, texSize) * w;
            wSum += w;
        }
    }
    return (abs(wSum) > 1e-5) ? (sum / wSum) : sampleUvClamped(outSampleUv, texSize);
}

vec3 sampleBlurred(vec2 uv, float radius, vec2 texel, float mode) {
    // M-27b: 0 = gaussian (gblur sigma=radius), 1 = box (boxblur radius r),
    // 2 = avg (avgblur size r). The old code mapped box and avg to one branch.
    if (mode > 1.5) {
        // avgblur averages an r x r window: half-width r/2.
        vec2 s = texel * max(0.5, radius * 0.5);
        vec3 acc = texture(source, uv).rgb;
        acc += texture(source, uv + vec2( s.x,  0.0)).rgb;
        acc += texture(source, uv + vec2(-s.x,  0.0)).rgb;
        acc += texture(source, uv + vec2( 0.0,  s.y)).rgb;
        acc += texture(source, uv + vec2( 0.0, -s.y)).rgb;
        acc += texture(source, uv + vec2( s.x,  s.y)).rgb;
        acc += texture(source, uv + vec2(-s.x,  s.y)).rgb;
        acc += texture(source, uv + vec2( s.x, -s.y)).rgb;
        acc += texture(source, uv + vec2(-s.x, -s.y)).rgb;
        return acc / 9.0;
    }
    if (mode > 0.5) {
        // boxblur radius r: uniform 3x3 sampled across the (2r+1) box.
        vec2 s = texel * max(1.0, radius * 0.9);
        vec3 acc = texture(source, uv).rgb;
        acc += texture(source, uv + vec2( s.x,  0.0)).rgb;
        acc += texture(source, uv + vec2(-s.x,  0.0)).rgb;
        acc += texture(source, uv + vec2( 0.0,  s.y)).rgb;
        acc += texture(source, uv + vec2( 0.0, -s.y)).rgb;
        acc += texture(source, uv + vec2( s.x,  s.y)).rgb;
        acc += texture(source, uv + vec2(-s.x,  s.y)).rgb;
        acc += texture(source, uv + vec2( s.x, -s.y)).rgb;
        acc += texture(source, uv + vec2(-s.x, -s.y)).rgb;
        return acc / 9.0;
    }
    // M-27a: 5x5 separable Gaussian with sigma = radius (matches gblur=sigma=r far
    // better than the old 13-tap kernel whose effective sigma was ~0.76r).
    // 1D weights at offsets 0, +/-sigma, +/-2sigma: 0.4026 / 0.2442 / 0.0545.
    vec2 s = texel * max(0.5, radius);
    const float w0 = 0.4026;
    const float w1 = 0.2442;
    const float w2 = 0.0545;
    vec3 acc = vec3(0.0);
    for (int y = -2; y <= 2; ++y) {
        float wy = (y == 0) ? w0 : ((y == 1 || y == -1) ? w1 : w2);
        for (int x = -2; x <= 2; ++x) {
            float wx = (x == 0) ? w0 : ((x == 1 || x == -1) ? w1 : w2);
            acc += texture(source, uv + vec2(float(x), float(y)) * s).rgb * (wx * wy);
        }
    }
    return acc;
}

void main() {
    vec2 texSize = max(vec2(1.0), uSrcTexSize);
    vec2 dispSize = max(vec2(1.0), uDispSize);
    vec2 targetGrid = (uResized > 0.5) ? max(vec2(1.0), uTargetSize) : texSize;
    int algo = int(uScaleAlgo + 0.5);

    vec2 sampleUv = qt_TexCoord0;
    vec2 effDest = dispSize;
    vec4 baseSample = sampleWithScaleAlgo(qt_TexCoord0, texSize, dispSize, targetGrid, algo,
                                          sampleUv, effDest);
    float alpha = clamp(baseSample.a, 0.0, 1.0);
    vec3 rgb = (alpha > 0.0001) ? clamp(baseSample.rgb / alpha, 0.0, 1.0) : vec3(0.0);

    if (uFxEnabled > 0.5) {
        vec2 fxTexel = (uResized > 0.5) ? (1.0 / max(vec2(1.0), min(texSize, targetGrid))) : uTexelSize;

        // 1. Spatial Blur (Gaussian or Box/Avg)
        if (uBlur > 0.01) {
            rgb = sampleBlurred(sampleUv, uBlur, fxTexel, uBlurMode);
        }

        // 2. Unsharp Mask Sharpen
        if (uSharpen > 0.005) {
            vec2 stepUv = fxTexel * 1.25;
            vec3 n = sampleUvClamped(sampleUv + vec2(0.0, -stepUv.y), texSize).rgb;
            vec3 s = sampleUvClamped(sampleUv + vec2(0.0,  stepUv.y), texSize).rgb;
            vec3 e = sampleUvClamped(sampleUv + vec2( stepUv.x, 0.0), texSize).rgb;
            vec3 w = sampleUvClamped(sampleUv + vec2(-stepUv.x, 0.0), texSize).rgb;
            vec3 avg = (n + s + e + w) * 0.25;
            rgb = rgb + (rgb - avg) * (uSharpen * 2.2);
        }

        // 3. Color EQ matching FFmpeg eq=brightness:contrast:saturation
        rgb = (rgb - 0.5) * uContrast + 0.5 + uBrightness;
        float luma = dot(rgb, vec3(0.299, 0.587, 0.114));
        rgb = mix(vec3(luma), rgb, uSaturation);
        rgb = clamp(rgb, 0.0, 1.0);

        // 4. Filter Presets matching FFmpeg exactly
        int mode = int(uFilterMode + 0.5);
        if (mode == 1) {
            // Grayscale (hue=s=0)
            float g = dot(rgb, vec3(0.299, 0.587, 0.114));
            rgb = vec3(g);
        } else if (mode == 2) {
            // Sepia (colorchannelmixer)
            rgb = vec3(
                dot(rgb, vec3(0.393, 0.769, 0.189)),
                dot(rgb, vec3(0.349, 0.686, 0.168)),
                dot(rgb, vec3(0.272, 0.534, 0.131))
            );
        } else if (mode == 3) {
            // Invert (negate)
            rgb = 1.0 - rgb;
        } else if (mode == 4) {
            // Cool (colorbalance)
            vec3 mid = 1.0 - abs(rgb - 0.5);
            rgb += vec3(-0.07, 0.02, 0.14) * mid;
        } else if (mode == 5) {
            // Warm (colorbalance)
            vec3 mid = 1.0 - abs(rgb - 0.5);
            rgb += vec3(0.13, 0.05, -0.09) * mid;
        }

        rgb = clamp(rgb, 0.0, 1.0);
    }

    fragColor = vec4(rgb * alpha, alpha) * qt_Opacity;
}
