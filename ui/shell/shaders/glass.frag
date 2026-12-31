#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 surfaceSize;
    vec2 surfaceOrigin;
    vec2 viewportSize;
    float cornerRadius;
    float pressedAmount;
    float selectedAmount;
    float tintAmount;
    vec4 materialTint;
    float edgeStrength;
};
layout(binding = 1) uniform sampler2D wallpaper;

vec2 wallpaperUV(vec2 point)
{
    vec2 imageSize = vec2(390.0, 844.0);
    float crop = max(viewportSize.x / imageSize.x, viewportSize.y / imageSize.y);
    vec2 extent = imageSize * crop;
    return clamp((point - viewportSize * 0.5) / extent + 0.5, vec2(0.001), vec2(0.999));
}

void main()
{
    vec2 halfSize = surfaceSize * 0.5;
    float radius = min(cornerRadius, min(halfSize.x, halfSize.y));
    vec2 point = qt_TexCoord0 * surfaceSize - halfSize;
    vec2 edge = abs(point) - halfSize + radius;
    float distance = length(max(edge, vec2(0.0))) + min(max(edge.x, edge.y), 0.0) - radius;
    float alpha = 1.0 - smoothstep(-0.8, 0.8, distance);
    vec2 normal = sign(point) * max(edge, vec2(0.0));
    if (dot(normal, normal) < 0.001)
        normal = abs(point.x) / max(halfSize.x, 1.0) > abs(point.y) / max(halfSize.y, 1.0)
               ? vec2(sign(point.x), 0.0) : vec2(0.0, sign(point.y));
    normal = normalize(normal + vec2(0.00001));
    float rim = exp(-max(-distance, 0.0) / max(4.0, radius * 0.33)) * edgeStrength;
    vec2 lens = point * 0.985 - normal * rim * (4.0 + pressedAmount * 2.5);
    vec2 samplePoint = surfaceOrigin + halfSize + lens;
    vec2 blur = vec2(2.5, 2.5);
    vec3 base = texture(wallpaper, wallpaperUV(samplePoint)).rgb * 0.4;
    base += texture(wallpaper, wallpaperUV(samplePoint + vec2(blur.x, 0.0))).rgb * 0.15;
    base += texture(wallpaper, wallpaperUV(samplePoint - vec2(blur.x, 0.0))).rgb * 0.15;
    base += texture(wallpaper, wallpaperUV(samplePoint + vec2(0.0, blur.y))).rgb * 0.15;
    base += texture(wallpaper, wallpaperUV(samplePoint - vec2(0.0, blur.y))).rgb * 0.15;
    base = mix(base, materialTint.rgb, tintAmount);
    base = mix(base, vec3(0.93, 0.96, 0.98), selectedAmount * 0.91);
    float light = pow(max(dot(normal, normalize(vec2(-0.45, -0.9))), 0.0), 3.0);
    float reflection = rim * rim * (0.07 + light * 0.47);
    base += vec3(0.82, 0.95, 1.0) * reflection;
    base += pressedAmount * 0.055;
    fragColor = vec4(clamp(base, 0.0, 1.0) * alpha, alpha) * qt_Opacity;
}
