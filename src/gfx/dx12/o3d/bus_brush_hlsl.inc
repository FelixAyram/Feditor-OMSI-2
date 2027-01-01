R"(
// The driven bus against the scenery (pipeline.cpp make_bus_twins puts this into the scene's shaders). gBusBox, three
// a section: centre and half height | forward x y, half width, half length | rise along, rise across, speed m/s, in use.
float3 BusLocal(int i, float3 p) { // across to the right, along, up, all from the section's centre
    const float4 a = gBusBox[i * 3], b = gBusBox[i * 3 + 1], c = gBusBox[i * 3 + 2];
    const float3 d = p - a.xyz;
    const float along = dot(d.xy, b.xy), across = dot(d.xy, float2(b.y, -b.x));
    return float3(across, along, d.z - along * c.x - across * c.y);
}
bool InBus(float3 p) {
    bool on = false;
    [unroll] for (int i = 0; i < 4; ++i) {
        const float3 l = abs(BusLocal(i, p));
        on = on || (gBusBox[i * 3 + 2].w > 0.5 && l.x < gBusBox[i * 3 + 1].z && l.y < gBusBox[i * 3 + 1].w && l.z < gBusBox[i * 3].w);
    }
    return on;
}
// Where a point of a plant rooted at root goes: aside, to the flank its stem is on, or up over the roof. What lies within
// half a metre of the bus is pressed together against it and keeps its order, so that no leaf passes another.
float3 BusBend(float3 p, float3 root) {
    [unroll] for (int i = 0; i < 4; ++i) {
        const float4 b = gBusBox[i * 3 + 1], c = gBusBox[i * 3 + 2];
        if (c.w > 0.5) {
            const float hz = gBusBox[i * 3].w;
            const float3 l = BusLocal(i, p);
            const float side = BusLocal(i, root).x >= 0.0 ? 1.0 : -1.0;
            const float speed = saturate(abs(c.z) / 12.0), way = c.z < 0.0 ? -1.0 : 1.0;
            // along: it gives way over the last metre before the nose; behind the tail it comes back and swings
            const float past = abs(l.y) - b.w;
            float on = 1.0 - smoothstep(0.0, 1.3, past);
            if (past > 0.0 && l.y * way < 0.0) on -= 0.35 * speed * exp(-past / 1.6) * sin(past * 2.2);
            // the foot of the stem stays where it grows (the bus's floor covers what lies between)
            on *= smoothstep(-0.4, 0.35, l.z + hz);
            const float over = smoothstep(-1.0, -0.45, l.z - hz); // near the roof: up, not aside
            const float q = side * l.x, d = b.z + 0.5 - q;
            const float aside = d > 0.0 ? (b.z + 0.03 + 0.47 * exp(-d / 0.47)) - q : 0.0;
            const float dz = hz + 0.4 - l.z;
            const float up = dz > 0.0 ? (hz + 0.03 + 0.37 * exp(-dz / 0.37)) - l.z : 0.0;
            const float wa = on * (1.0 - over) * (1.0 - smoothstep(0.0, 1.5, -q - b.z));
            const float wu = on * over * (1.0 - smoothstep(0.0, 0.5, abs(l.x) - b.z));
            // rubbed along by the bus, and shaking
            const float rub = saturate(max(wa * saturate(d / 0.5), wu * saturate(dz / 0.4)));
            const float shake = rub * speed * 0.06;
            const float t = gTime * 27.0;
            const float2 right = float2(b.y, -b.x);
            p.xy += right * side * (aside * wa + shake * (1.0 + sin(t + p.z * 5.0 + p.x * 3.0))); // (outwards only: not into the bus)
            p.xy += b.xy * (way * speed * 0.35 * rub);
            p.z += up * wu + shake * sin(t * 1.3 + p.x * 4.0 + p.y * 5.0);
        }
    }
    return p;
}
)"
