#version 460 core

out vec4 FragColor;

in vec3 v_Color;
in vec3 v_Edge;
flat in vec2 v_Shape;

float Cover(float distance) {
    return clamp(distance + 0.5, 0.0, 1.0);
}

void main() {
    float alpha;

    if (v_Shape.x < 0.5) {
        alpha = Cover(v_Shape.y - abs(v_Edge.x)) * Cover(v_Edge.y) * Cover(v_Edge.z);
    }

    else if (v_Shape.x < 1.5) {
        alpha = Cover(min(v_Edge.x, min(v_Edge.y, v_Edge.z)));
    }

    else {
        alpha = Cover(v_Shape.y - abs(v_Edge.x)) * Cover(v_Shape.y - abs(v_Edge.y));
    }

    if (alpha <= 0.0) discard;

    FragColor = vec4(v_Color, alpha);
}
