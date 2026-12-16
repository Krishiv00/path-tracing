#version 460 core

layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec3 a_Other;
layout(location = 2) in vec3 a_Color;
layout(location = 3) in vec4 a_Shape;

uniform mat4 u_VP;
uniform vec2 u_Viewport;

out vec3 v_Color;
out vec3 v_Edge;
flat out vec2 v_Shape;

const float Near = 0.01;
const float Margin = 1.0;

vec2 ToPixels(vec4 clip) {
    return clip.xy / clip.w * 0.5 * u_Viewport;
}

void Emit(vec2 pixels) {
    gl_Position = vec4(pixels / (0.5 * u_Viewport), 0.0, 1.0);
}

void Cull() {
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
}

void main() {
    v_Color = a_Color;

    const int kind = int(a_Shape.x);
    const int corner = int(a_Shape.y);

    vec4 a = u_VP * vec4(a_Position, 1.0);

    if (kind == 0) {
        vec4 b = u_VP * vec4(a_Other, 1.0);

        if (a.w < Near && b.w < Near) { Cull(); return; }
        if (a.w < Near) a = mix(a, b, (Near - a.w) / (b.w - a.w));
        else if (b.w < Near) b = mix(b, a, (Near - b.w) / (a.w - b.w));

        const bool end = corner == 2 || corner == 3;
        const float side = (corner == 0 || corner == 3) ? -1.0 : 1.0;

        const vec2 here = ToPixels(a), other = ToPixels(b);
        const vec2 span = end ? here - other : other - here;
        const float reach = length(span);
        const vec2 direction = reach > 1e-3 ? span / reach : vec2(1.0, 0.0);

        const float radius = a_Shape.z * 0.5;
        const float extent = radius + Margin;
        const float along = end ? reach + extent : -extent;

        Emit(here + vec2(-direction.y, direction.x) * (side * extent) + direction * (end ? extent : -extent));

        v_Edge = vec3(side * extent, along, reach - along);
        v_Shape = vec2(0.0, radius);
        return;
    }

    if (a.w < Near) { Cull(); return; }
    const vec2 center = ToPixels(a);

    if (kind == 1) {
        vec4 b = u_VP * vec4(a_Other, 1.0);
        if (b.w < Near) { Cull(); return; }

        const vec2 span = center - ToPixels(b);
        const float reach = length(span);
        if (reach < 2.0) { Cull(); return; }

        const vec2 direction = span / reach;
        const vec2 normal = vec2(-direction.y, direction.x);

        const float L = a_Shape.z, W = a_Shape.w;
        const vec2 tri[3] = vec2[](center + direction * L, center + normal * W, center - normal * W);

        const float slant = sqrt(W * W + L * L);
        const float grow = Margin * (W + slant) / (W * L);

        const vec2 middle = (tri[0] + tri[1] + tri[2]) / 3.0;
        Emit(tri[corner] + (tri[corner] - middle) * grow);

        vec3 bary = vec3(-grow / 3.0);
        bary[corner] += 1.0 + grow;

        v_Edge = bary * vec3(L, 2.0 * W * L / slant, 2.0 * W * L / slant);
        v_Shape = vec2(1.0, 0.0);
        return;
    }

    const vec2 offset = vec2(corner == 0 || corner == 3 ? -1.0 : 1.0, corner < 2 ? -1.0 : 1.0) * (a_Shape.z + Margin);

    Emit(center + offset);

    v_Edge = vec3(offset, 0.0);
    v_Shape = vec2(2.0, a_Shape.z);
}
