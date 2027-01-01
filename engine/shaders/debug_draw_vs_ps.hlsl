#include "debug_draw_vs_ps.generated.hlsl"
#include "color.hlsl"
#include "debug_font.hlsl"

// Style: width in 1/16 pixels in 16 bits, depth mode in 2 bits, whether sizes are pixels in 1 bit, ShapeKind from bit 20.
static const uint DEPTH_DIMMED = 0;
static const uint DEPTH_TESTED = 1;

static const uint KIND_BOX        = 0;
static const uint KIND_SPHERE     = 1;
static const uint KIND_HEMISPHERE = 2;
static const uint KIND_CYLINDER   = 3;

static const float PI             = 3.14159265;
static const float DIMMED_ALPHA   = 0.25;
static const float SURFACE_ALPHA  = 0.25;
static const float DEPTH_MARGIN   = 0.003; // Shapes on a surface must not flicker, even if the depth moves with TAA.
static const uint  CIRCLE_SIDES   = 32;    // As in debug_draw_pass.cpp.
static const uint  SPHERE_SECTORS = 16;
static const uint  SPHERE_RINGS   = 8;

struct Varyings {
    float4 position : SV_Position;
    float2 cell : CELL;
    nointerpolation float4 color : COLOR;
    nointerpolation uint mode : MODE;
    nointerpolation uint glyph : GLYPH;
};

static const float2 CORNERS[6] = {float2(0, 0), float2(0, 1), float2(1, 0), float2(1, 0), float2(0, 1), float2(1, 1)};

float4 unpack_color(uint color) {
    const float4 value = float4((color.xxxx >> uint4(0, 8, 16, 24)) & 0xFF) / 255.0;
    return float4(srgb_to_linear(value.rgb), value.a);
}

uint get_depth_mode(uint style) {
    return (style >> 16) & 3;
}

bool is_pixel_size(uint style) {
    return ((style >> 18) & 1) != 0;
}

float4 to_clip(float3 position) {
    return mul(constants.clip_from_world, float4(position, 1.0));
}

// Meters per pixel at a position, whose distance is w.
float get_pixel_size(float3 position) {
    return max(to_clip(position).w, constants.near_distance) * constants.pixel_size;
}

Varyings make_output(float4 position, uint color, uint style, float alpha) {
    Varyings output;
    output.position = position;
    output.cell     = 0.0;
    output.color    = unpack_color(color) * float4(1.0, 1.0, 1.0, alpha);
    output.mode     = get_depth_mode(style);
    output.glyph    = 0;
    return output;
}

// One corner of the rectangle around a line, which has the same width at every distance.
Varyings make_line(float3 start, float3 end, uint color, uint style, uint vertex) {
    float4 a = to_clip(start);
    float4 b = to_clip(end);

    // The part behind the camera would be mirrored.
    const float near = constants.near_distance;
    if (a.w < near && b.w < near) {
        return make_output(float4(0.0, 0.0, -1.0, 1.0), color, style, 0.0);
    }

    const float cut = (near - a.w) / (b.w - a.w);
    if (a.w < near) {
        a = lerp(a, b, cut);
    } else if (b.w < near) {
        b = lerp(a, b, cut);
    }

    const float2 corner    = CORNERS[vertex];
    const float2 start_px  = a.xy / a.w / constants.pixel_to_clip;
    const float2 end_px    = b.xy / b.w / constants.pixel_to_clip;
    const float2 direction = end_px - start_px;
    const float  size      = length(direction);
    const float2 along     = size > 1e-4 ? direction / size : float2(1.0, 0.0);
    const float  width     = max(float(style & 0xFFFF) / 16.0, 1.0);
    const float2 offset    = float2(-along.y, along.x) * (corner.y - 0.5) + along * (corner.x - 0.5);
    float4       position  = corner.x > 0.5 ? b : a;
    position.xy += offset * width * constants.pixel_to_clip * position.w;
    return make_output(position, color, style, 1.0);
}

Varyings line_vs(uint vertex : SV_VertexID, uint instance : SV_InstanceID) {
    const Line item = items.Load<Line>(instance * sizeof(Line));
    const float scale = is_pixel_size(item.style) ? get_pixel_size(item.start) : 1.0;
    return make_line(item.start, item.start + (item.end - item.start) * scale, item.color, item.style, vertex);
}

float3 to_world(Shape shape, float3 position) {
    position.xy *= lerp(shape.taper, 1.0, position.z * 0.5 + 0.5);
    const float  m[12]  = shape.world_from_shape;
    const float3 center = float3(m[3], m[7], m[11]);
    const float3 offset = float3(
        dot(float3(m[0], m[1], m[2]), position),
        dot(float3(m[4], m[5], m[6]), position),
        dot(float3(m[8], m[9], m[10]), position)
    );
    return center + offset * (is_pixel_size(shape.style) ? get_pixel_size(center) : 1.0);
}

float2 get_circle_point(uint index, uint count) {
    const float angle = float(index) * 2.0 * PI / float(count);
    return float2(cos(angle), sin(angle));
}

float3 get_box_corner(uint axis, float side, float2 corner) {
    const float3 value = float3(side, corner);
    return axis == 0 ? value.xyz : axis == 1 ? value.zxy : value.yzx;
}

// Ends of one line of the outline. The pass draws as many lines as the kind has.
float3 get_outline_point(uint kind, uint index, uint end) {
    if (kind == KIND_BOX) {
        return get_box_corner(index / 4, end * 2.0 - 1.0, float2(index & 1, (index >> 1) & 1) * 2.0 - 1.0);
    }

    const float2 circle = get_circle_point(index % CIRCLE_SIDES + end, CIRCLE_SIDES);
    const uint   part   = index / CIRCLE_SIDES;
    if (kind == KIND_SPHERE) {
        return part == 0 ? float3(circle, 0.0) : part == 1 ? float3(circle.x, 0.0, circle.y) : float3(0.0, circle);
    }

    if (kind == KIND_HEMISPHERE && part == 1) {
        const float2 arc = get_circle_point(index % (CIRCLE_SIDES / 2) + end, CIRCLE_SIDES);
        return index % CIRCLE_SIDES < CIRCLE_SIDES / 2 ? float3(arc.x, 0.0, arc.y) : float3(0.0, arc);
    }

    if (kind == KIND_CYLINDER) {
        return part == 2 ? float3(get_circle_point(index % 4, 4), end * 2.0 - 1.0) : float3(circle, part * 2.0 - 1.0);
    }

    return float3(circle, 0.0);
}

Varyings outline_vs(uint vertex : SV_VertexID, uint instance : SV_InstanceID) {
    const Shape  shape = items.Load<Shape>(instance * sizeof(Shape));
    const uint   kind  = shape.style >> 20;
    const float3 start = to_world(shape, get_outline_point(kind, vertex / 6, 0));
    const float3 end   = to_world(shape, get_outline_point(kind, vertex / 6, 1));
    return make_line(start, end, shape.color, shape.style, vertex % 6);
}

float3 get_surface_point(uint kind, uint vertex) {
    const float2 corner = CORNERS[vertex % 6];
    const uint   cell   = vertex / 6;
    if (kind == KIND_BOX) {
        return get_box_corner(cell / 2, (cell & 1) * 2.0 - 1.0, corner * 2.0 - 1.0);
    }

    if (kind == KIND_SPHERE || kind == KIND_HEMISPHERE) {
        const float  ring      = float(cell / SPHERE_SECTORS) + corner.y;
        const float  elevation = (kind == KIND_SPHERE ? ring - SPHERE_RINGS / 2 : ring) * PI / SPHERE_RINGS;
        const float2 circle    = get_circle_point(cell % SPHERE_SECTORS + uint(corner.x), SPHERE_SECTORS);
        return float3(circle * cos(elevation), sin(elevation));
    }

    const float2 circle = get_circle_point(cell % CIRCLE_SIDES + uint(corner.x), CIRCLE_SIDES);
    if (kind == KIND_CYLINDER) {
        const uint part = cell / CIRCLE_SIDES;
        return part == 0 ? float3(circle, corner.y * 2.0 - 1.0) : float3(circle * corner.y, part == 1 ? 1.0 : -1.0);
    }

    return float3(circle * corner.y, 0.0);
}

Varyings surface_vs(uint vertex : SV_VertexID, uint instance : SV_InstanceID) {
    const Shape shape = items.Load<Shape>(instance * sizeof(Shape));
    return make_output(
        to_clip(to_world(shape, get_surface_point(shape.style >> 20, vertex))),
        shape.color,
        shape.style,
        SURFACE_ALPHA
    );
}

Varyings letter_vs(uint vertex : SV_VertexID, uint instance : SV_InstanceID) {
    const Letter item     = items.Load<Letter>(instance * sizeof(Letter));
    const float2 corner   = CORNERS[vertex];
    float4       position = to_clip(item.position);
    if (position.w < constants.near_distance) {
        return make_output(float4(0.0, 0.0, -1.0, 1.0), item.color, item.style, 0.0);
    }

    // Whole pixels keep the letters sharp.
    const float2 cell   = corner * float2(DEBUG_LETTER_SIZE);
    const float2 anchor = round((position.xy / position.w * float2(1.0, -1.0) + 1.0) / constants.pixel_to_clip);
    const float2 clip   = (anchor + item.offset + cell) * constants.pixel_to_clip - 1.0;
    position.xy         = clip * float2(1.0, -1.0) * position.w;

    Varyings output = make_output(position, item.color, item.style, 1.0);
    output.cell     = cell;
    output.glyph    = item.glyph;
    return output;
}

float4 shade(Varyings input) {
    float4 color = input.color;
    if (input.mode == DEPTH_DIMMED || input.mode == DEPTH_TESTED) {
        // Depth is reversed, so larger values are closer.
        const float scene_depth = depth.Load(int3(input.position.xy * constants.depth_scale, 0));
        if (input.position.z < scene_depth * (1.0 - DEPTH_MARGIN)) {
            if (input.mode == DEPTH_TESTED) {
                discard;
            }

            color.a *= DIMMED_ALPHA;
        }
    }

    if (constants.is_srgb_target == 0) {
        color.rgb = linear_to_srgb(color.rgb);
    }

    return color;
}

float4 surface_ps(Varyings input) : SV_Target {
    return shade(input);
}

float4 letter_ps(Varyings input) : SV_Target {
    if (!debug_font_covers(input.glyph, min(uint2(input.cell), DEBUG_LETTER_SIZE - 1))) {
        discard;
    }

    return shade(input);
}
