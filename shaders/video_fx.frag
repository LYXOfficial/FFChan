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
};

layout(binding = 1) uniform sampler2D source;

vec3 sampleBlurred(vec2 uv, float radius, vec2 texel, float mode) {
    if (mode >= 0.5) {
        vec2 stepUv = texel * max(1.0, radius * 0.9);
        vec3 sum = texture(source, uv).rgb;
        sum += texture(source, uv + vec2( stepUv.x,  0.0)).rgb;
        sum += texture(source, uv + vec2(-stepUv.x,  0.0)).rgb;
        sum += texture(source, uv + vec2( 0.0,  stepUv.y)).rgb;
        sum += texture(source, uv + vec2( 0.0, -stepUv.y)).rgb;
        sum += texture(source, uv + vec2( stepUv.x,  stepUv.y)).rgb;
        sum += texture(source, uv + vec2(-stepUv.x,  stepUv.y)).rgb;
        sum += texture(source, uv + vec2( stepUv.x, -stepUv.y)).rgb;
        sum += texture(source, uv + vec2(-stepUv.x, -stepUv.y)).rgb;
        return sum / 9.0;
    }

    vec3 acc = texture(source, uv).rgb * 0.20;
    vec2 r1 = texel * (radius * 0.85);
    vec2 r2 = texel * (radius * 1.70);

    acc += texture(source, uv + vec2( r1.x,  0.0)).rgb * 0.10;
    acc += texture(source, uv + vec2(-r1.x,  0.0)).rgb * 0.10;
    acc += texture(source, uv + vec2( 0.0,  r1.y)).rgb * 0.10;
    acc += texture(source, uv + vec2( 0.0, -r1.y)).rgb * 0.10;

    acc += texture(source, uv + vec2( r1.x,  r1.y)).rgb * 0.05;
    acc += texture(source, uv + vec2(-r1.x,  r1.y)).rgb * 0.05;
    acc += texture(source, uv + vec2( r1.x, -r1.y)).rgb * 0.05;
    acc += texture(source, uv + vec2(-r1.x, -r1.y)).rgb * 0.05;

    acc += texture(source, uv + vec2( r2.x,  0.0)).rgb * 0.05;
    acc += texture(source, uv + vec2(-r2.x,  0.0)).rgb * 0.05;
    acc += texture(source, uv + vec2( 0.0,  r2.y)).rgb * 0.05;
    acc += texture(source, uv + vec2( 0.0, -r2.y)).rgb * 0.05;
    return acc;
}

void main() {
    vec4 baseSample = texture(source, qt_TexCoord0);
    float alpha = baseSample.a;
    vec3 rgb = (alpha > 0.0001) ? (baseSample.rgb / alpha) : vec3(0.0);

    // 1. Spatial Blur (Gaussian or Box/Avg)
    if (uBlur > 0.01) {
        rgb = sampleBlurred(qt_TexCoord0, uBlur, uTexelSize, uBlurMode);
    }

    // 2. Unsharp Mask Sharpen
    if (uSharpen > 0.005) {
        vec2 stepUv = uTexelSize * 1.25;
        vec3 n = texture(source, qt_TexCoord0 + vec2(0.0, -stepUv.y)).rgb;
        vec3 s = texture(source, qt_TexCoord0 + vec2(0.0,  stepUv.y)).rgb;
        vec3 e = texture(source, qt_TexCoord0 + vec2( stepUv.x, 0.0)).rgb;
        vec3 w = texture(source, qt_TexCoord0 + vec2(-stepUv.x, 0.0)).rgb;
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
    fragColor = vec4(rgb * alpha, alpha) * qt_Opacity;
}
