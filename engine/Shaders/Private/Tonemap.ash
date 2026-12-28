cbuffer TonemapConstants : register(b0)
{
    float4 ExposureAndFlags;
};

Texture2D<float4> SceneColor : register(t0);

float4 VSMain(uint vertex : SV_VertexID) : SV_POSITION
{
    const float2 corner = float2((vertex << 1) & 2, vertex & 2);
    return float4(corner * float2(2, -2) + float2(-1, 1), 0, 1);
}

float3 MapToDisplayLinear(float3 rgb, float exposure, bool clampHighlights)
{
    const float3 linearColor = max(rgb * exposure, 0.0f);
    return clampHighlights ? saturate(linearColor) : linearColor / (1.0f + linearColor);
}

float DisplayContrast(float3 rgb, float exposure, bool clampHighlights)
{
    const float luminance = dot(max(rgb, 0.0f), float3(0.2126f, 0.7152f, 0.0722f)) * exposure;
    return sqrt(clampHighlights ? saturate(luminance) : luminance / (1.0f + luminance));
}

float SceneContrast(int2 pixel, int2 lastPixel, float exposure, bool clampHighlights)
{
    return DisplayContrast(SceneColor.Load(int3(clamp(pixel, int2(0, 0), lastPixel), 0)).rgb,
        exposure, clampHighlights);
}

float3 DisplayNeighbor(int2 pixel, int2 lastPixel, float exposure, bool clampHighlights)
{
    return MapToDisplayLinear(SceneColor.Load(int3(clamp(pixel, int2(0, 0), lastPixel), 0)).rgb,
        exposure, clampHighlights);
}

float2 FindEdgeEndpoint(int2 pixel, int2 tangent, int2 normal, int2 lastPixel, float edgeCenter,
    float threshold, float exposure, bool clampHighlights)
{
    [loop]
    for (int distance = 1; distance <= 5; ++distance)
    {
        const int2 next = pixel + tangent * distance;
        const float delta = 0.5f * (SceneContrast(next, lastPixel, exposure, clampHighlights) +
            SceneContrast(next + normal, lastPixel, exposure, clampHighlights)) - edgeCenter;
        if (abs(delta) >= threshold)
            return float2(distance, delta);
    }
    return float2(8, 0);
}

float3 FilterSceneEdge(int2 pixel, int2 lastPixel, float3 centerLinear, float center, float exposure, bool clampHighlights)
{
    const int2 x = int2(1, 0);
    const int2 y = int2(0, 1);
    const float north = SceneContrast(pixel - y, lastPixel, exposure, clampHighlights);
    const float south = SceneContrast(pixel + y, lastPixel, exposure, clampHighlights);
    const float west = SceneContrast(pixel - x, lastPixel, exposure, clampHighlights);
    const float east = SceneContrast(pixel + x, lastPixel, exposure, clampHighlights);
    const float darkest = min(center, min(min(north, south), min(west, east)));
    const float brightest = max(center, max(max(north, south), max(west, east)));
    const float contrast = brightest - darkest;
    if (contrast < max(0.034f, 0.128f * brightest))
        return centerLinear;

    const float nw = SceneContrast(pixel - x - y, lastPixel, exposure, clampHighlights);
    const float ne = SceneContrast(pixel + x - y, lastPixel, exposure, clampHighlights);
    const float sw = SceneContrast(pixel - x + y, lastPixel, exposure, clampHighlights);
    const float se = SceneContrast(pixel + x + y, lastPixel, exposure, clampHighlights);
    const float crossPeak = max(max(north, south), max(west, east));
    const float diagonalPeak = max(max(nw, ne), max(sw, se));
    const float ringPeak = max(crossPeak, diagonalPeak);
    // Spread a solitary bright texel to its immediate axial neighbors. Broad highlights
    // and continuous edges use the edge filter below.
    if (center - ringPeak >= 0.30f && ringPeak - darkest < 0.12f)
    {
        const float3 surround = (DisplayNeighbor(pixel - x, lastPixel, exposure, clampHighlights) +
            DisplayNeighbor(pixel + x, lastPixel, exposure, clampHighlights) +
            DisplayNeighbor(pixel - y, lastPixel, exposure, clampHighlights) +
            DisplayNeighbor(pixel + y, lastPixel, exposure, clampHighlights)) * 0.25f;
        return lerp(centerLinear, surround, 0.36f);
    }
    if (crossPeak - max(center, diagonalPeak) >= 0.30f)
    {
        const int2 towardPeak = crossPeak == north ? -y : crossPeak == south ? y : crossPeak == west ? -x : x;
        const float verticalOthers = max(towardPeak.y < 0 ? 0.0f : north, towardPeak.y > 0 ? 0.0f : south);
        const float horizontalOthers = max(towardPeak.x < 0 ? 0.0f : west, towardPeak.x > 0 ? 0.0f : east);
        const float others = max(max(center, diagonalPeak), max(verticalOthers, horizontalOthers));
        if (others - darkest < 0.12f &&
            SceneContrast(pixel + 2 * towardPeak, lastPixel, exposure, clampHighlights) - darkest < 0.12f)
            return lerp(centerLinear, DisplayNeighbor(pixel + towardPeak, lastPixel, exposure, clampHighlights), 0.09f);
    }
    const float horizontal = 2.0f * abs(north + south - 2.0f * center) +
        abs(nw + sw - 2.0f * west) + abs(ne + se - 2.0f * east);
    const float vertical = 2.0f * abs(west + east - 2.0f * center) +
        abs(nw + ne - 2.0f * north) + abs(sw + se - 2.0f * south);
    const bool alongX = horizontal >= vertical;
    const int2 tangent = alongX ? x : y;
    const float negative = alongX ? north : west;
    const float positive = alongX ? south : east;
    const bool stepNegative = abs(negative - center) >= abs(positive - center);
    const int2 normal = (alongX ? y : x) * (stepNegative ? -1 : 1);
    const float adjacent = stepNegative ? negative : positive;
    const float incident = alongX ? max(abs(west - center), abs(east - center)) :
        max(abs(north - center), abs(south - center));
    const float turn = alongX ? (stepNegative ? max(abs(nw - adjacent), abs(ne - adjacent)) :
        max(abs(sw - adjacent), abs(se - adjacent))) : (stepNegative ? max(abs(nw - adjacent), abs(sw - adjacent)) :
        max(abs(ne - adjacent), abs(se - adjacent)));
    // A straight edge already aligned with pixel centers has full coverage on both sides.
    if (max(incident, turn) < 0.12f * contrast)
        return centerLinear;

    const float edgeCenter = 0.5f * (center + adjacent);
    const float threshold = max(0.008f, 0.24f * abs(center - adjacent));
    // Search along the slope for the ends of the current stair step.
    const float2 before = FindEdgeEndpoint(pixel, -tangent, normal, lastPixel, edgeCenter, threshold, exposure, clampHighlights);
    const float2 after = FindEdgeEndpoint(pixel, tangent, normal, lastPixel, edgeCenter, threshold, exposure, clampHighlights);
    const float2 nearest = before.x <= after.x ? before : after;
    const bool crossesEdge = nearest.y != 0 && ((nearest.y < 0) != (center < edgeCenter));
    const float slopeWeight = crossesEdge ? 0.5f - nearest.x / (before.x + after.x) : 0.0f;
    const float neighborMean = (2.0f * (north + south + west + east) + nw + ne + sw + se) / 12.0f;
    const float feature = smoothstep(0.0f, 1.0f, abs(neighborMean - center) / contrast);
    const float weight = min(0.48f, max(slopeWeight, 0.64f * feature * feature));
    return lerp(centerLinear, DisplayNeighbor(pixel + normal, lastPixel, exposure, clampHighlights), weight);
}

float4 PSMain(float4 position : SV_POSITION) : SV_TARGET
{
    uint width, height;
    SceneColor.GetDimensions(width, height);
    const int2 lastPixel = int2(width, height) - 1;
    const int2 localPixel = clamp(int2(position.xy) - int2(ExposureAndFlags.zw), int2(0, 0), lastPixel);
    const float4 source = SceneColor.Load(int3(localPixel, 0));
    const uint options = uint(ExposureAndFlags.y);
    const bool antialias = (options & 4u) != 0u;
    const uint mode = options & 3u;
    if (mode == 1.0f)
        return source;
    const float exposure = exp2(ExposureAndFlags.x);
    const bool clampHighlights = mode == 2.0f;
    float3 mapped = MapToDisplayLinear(source.rgb, exposure, clampHighlights);
    if (antialias)
        mapped = FilterSceneEdge(localPixel, lastPixel, mapped, DisplayContrast(source.rgb, exposure, clampHighlights),
            exposure, clampHighlights);
    if ((options & 8u) != 0u)
    {
        // Apply a monotone toe and shoulder after resolving the subpixel edge.
        // Keep the original linear hue of middle greys and ease the brightest channels toward white.
        const float3 curve = mapped * (0.38f + mapped * (2.05f - 1.43f * mapped));
        const float peak = max(mapped.r, max(mapped.g, mapped.b));
        const float neutral = dot(curve, float3(.2126f, .7152f, .0722f));
        mapped = lerp(curve, max(neutral, curve), .22f * smoothstep(.72f, 1.0f, peak));
    }
    const float3 srgb = lerp(mapped * 12.92f,
        1.055f * pow(max(mapped, 0.0f), 1.0f / 2.4f) - 0.055f, step(0.0031308f, mapped));
    return float4(srgb, (options & 16u) != 0 ? 1.0f : source.a);
}
