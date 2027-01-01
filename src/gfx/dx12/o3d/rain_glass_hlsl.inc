// What the weather does to a window: a [matl_alphascale] Rain_Window_* pane is not its texture any more but the water
// on it (gMaterialMode 6), the snow (7), and the mist the passengers' breath leaves on its inner side. After openOMSI's
// 08_rain_glass.wgsl / 07_patterns_weather.wgsl (AGPL-3.0). Pulled in by the blended scene shader in internal.hpp.
// gOpacity = how wet, gHighlightR/G = the glass's own speed through the air (m/s, world xy), gHighlightB = the vehicle's
// heading (rad), gHighlightAmount = how far the defroster is, gEnvStrength = the mist on the windscreen, the sides and
// the rear pane (8 bits each), gPointSample = 1: the eye is in the vehicle.
R"(
float2 RgHash(float2 p) {
    const uint2 c = asuint(int2(floor(p)));
    uint a = c.x * 0x9e3779b9u ^ c.y * 0x85ebca6bu;
    a = (a ^ (a >> 16)) * 0x7feb352du;
    a = (a ^ (a >> 15)) * 0x846ca68bu;
    a = a ^ (a >> 16);
    uint b = a ^ 0x68bc21ebu;
    b = (b ^ (b >> 16)) * 0x7feb352du;
    b = (b ^ (b >> 15)) * 0x846ca68bu;
    b = b ^ (b >> 16);
    return float2((float)a, (float)b) * (1.0 / 4294967296.0);
}
float3 RgDome(float2 d, float r, float px) { // slope along the glass, cover
    const float rr = length(d) / max(r, 1e-5), aa = max(px / max(r, 1e-5), 0.02);
    const float seen = smoothstep(0.0, 0.9, r / max(px, 1e-6));
    const float cover = (1.0 - smoothstep(1.0 - aa, 1.0 + aa, rr)) * seen;
    const float cap = lerp(0.18, 0.6, smoothstep(0.6, 2.0, r / max(px, 1e-6))) * seen;
    float2 s = d / max(r, 1e-5) * cap;
    const float l = length(s);
    if (l > cap) s *= cap / max(l, 1e-5);
    return float3(s, cover);
}
float2 RgPatches(float2 q) {
    const float2 c = floor(q), f = q - c, w = f * f * (3.0 - 2.0 * f);
    return lerp(lerp(RgHash(c), RgHash(c + float2(1.0, 0.0)), w.x), lerp(RgHash(c + float2(0.0, 1.0)), RgHash(c + 1.0), w.x), w.y);
}
float2 RgTurn(float2 q, float a) {
    float s, c;
    sincos(a, s, c);
    return float2(q.x * c - q.y * s, q.x * s + q.y * c);
}
)"
// The water at q (metres over the glass, y down): xy = its slope, z = cover, w = the mist of fine droplets.
R"(
float4 RgWater(float2 q, float wet, float px, float foot, float facing, float2 air, float headOn, float tilt) {
    const float t = gTime;
    const float dropScale = lerp(1.2, 2.0, smoothstep(0.1, 0.8, wet)) * lerp(0.7, 1.0, smoothstep(0.0, 0.4, tilt));
    const float heavy = smoothstep(0.55, 1.0, wet);
    const float density = wet * wet * (1.0 + 0.65 * smoothstep(0.35, 0.9, wet) + 0.45 * saturate(length(air) / 20.0));
    // the airstream and the drop's weight say together which way it runs (at some 40 km/h they are even)
    float2 flow = float2(0.0, 1.0);
    const float2 aw = float2(air.x, air.y - headOn * 0.6);
    const float v2 = dot(aw, aw);
    const float blow = clamp(v2 / 130.0, 0.0, 3.0);
    flow += aw / max(sqrt(v2), 1e-4) * blow;
    const float fa = round(atan2(flow.x, flow.y) / 0.3926991) * 0.3926991;
    const float2 qr = RgTurn(q, fa);
    float best = 0.0, track = 0.0;
    float2 slope = float2(0.0, 0.0);
    // runners: a drop grown heavy lets go, slides in jerks and leaves a cleared track with beads in it
    const float laneW = 0.05, segH = 1.4;
    const float lane = floor(qr.x / laneW), seg0 = floor(qr.y / segH);
    [unroll] for (int k = 0; k < 2; ++k) {
        const float seg = seg0 - (float)k;
        const float2 h1 = RgHash(float2(lane * 1.7 + 3.0, seg * 2.3 + 11.0));
        [branch] if (h1.x < wet * (0.7 + 0.08 * blow + 0.2 * heavy)) {
            const float2 h2 = RgHash(float2(lane * 1.7 + 8.1, seg * 2.3 + 5.1));
            const float sit = 0.3 + 0.8 * h2.y;
            const float speed = (0.07 + 0.16 * h1.y * h1.y) * (1.0 + 0.7 * blow) * (1.0 + 0.4 * heavy);
            const float runLen = 0.9 + 0.3 * h2.y;
            const float period = sit + runLen / speed + 0.4;
            const float cycle = t / period + h2.x, tau = frac(cycle) * period;
            const float2 h3 = RgHash(float2(lane * 1.7 + 1.3, seg * 2.3 + 29.7) + floor(cycle) * float2(13.0, 41.0));
            const float st = max(tau - sit, 0.0), pulse = 0.18 + 0.25 * h3.x;
            const float travel = min((floor(st / pulse) + smoothstep(0.2, 0.9, frac(st / pulse))) * speed * pulse, runLen);
            const float vis = smoothstep(0.0, 0.2, tau) * (1.0 - smoothstep(period - 0.4, period, tau));
            const float y0 = (seg + 0.02 + 0.08 * h3.x) * segH, x0 = (lane + 0.4 + 0.2 * h3.y) * laneW;
            const float drift = (h2.y - 0.5) * 0.025;
            const float rh = dropScale * (0.001 + 0.0012 * h1.y * h1.y) * (1.0 + 0.9 * heavy) * lerp(0.3, 1.0, smoothstep(0.0, sit, tau));
            const float wob = 30.0 + 25.0 * h3.y, ph0 = h2.x * 6.283185;
            float2 hd = float2(qr.x - (x0 + drift * travel + 0.0015 * sin(travel * wob + ph0)), qr.y - (y0 + travel));
            hd.y *= hd.y > 0.0 ? 1.0 : 0.65;
            const float3 head = RgDome(hd, rh, px);
            if (head.z * vis > best) {
                best = head.z * vis;
                slope = RgTurn(head.xy, -fa);
            }
            const float along = qr.y - y0;
            if (along > 0.0 && along < travel - rh) {
                const float dxp = qr.x - (x0 + drift * along + 0.0015 * sin(along * wob + ph0));
                const float hw = rh * 0.7;
                track = max(track, (1.0 - smoothstep(hw * 0.6, hw, abs(dxp))) * vis);
                const float tailLen = min(travel, (0.08 + 0.4 * h1.y) * wet);
                const float tail = smoothstep(travel - tailLen, travel, along);
                const float3 fil = RgDome(float2(dxp, 0.0), rh * (0.12 + 0.35 * tail) * (0.8 + 0.2 * sin(along * 170.0 + h3.x * 6.283185)), px);
                if (fil.z * tail * vis > best) {
                    best = fil.z * tail * vis;
                    slope = RgTurn(fil.xy * 0.75, -fa);
                }
                const float bc = floor(along / 0.008);
                const float2 bh = RgHash(float2(lane * 3.1 + bc, seg * 1.9 + 41.0));
                if (bh.x < 0.35) {
                    const float3 bead = RgDome(float2(dxp, 0.0) - float2((bh.y - 0.5) * hw, (bc + 0.5) * 0.008 - along), 0.0004 + 0.0005 * bh.y, px);
                    if (bead.z * vis > best) {
                        best = bead.z * vis;
                        slope = RgTurn(bead.xy, -fa);
                    }
                }
            }
        }
    }
)"
// the drops that sit, in three sizes: they land, grow and dry up, each at its own pace
R"(
    const float2 patches = RgPatches(q * 12.0 + 3.1);
    static const float kCell[3] = {0.018, 0.005, 0.0085};
    [unroll] for (int la = 0; la < 3; ++la) {
        const float fl = (float)la, cellsz = dropScale * kCell[la], turn = 0.61 + fl * 1.37;
        const float2 g2 = RgTurn(q, turn) / cellsz + float2(fl * 17.3, fl * 5.1);
        const float2 c = floor(g2), timing = RgHash(c + 3.7);
        const float cycle = t / (4.0 + timing.y * 7.0) + timing.x, ph = frac(cycle);
        const float2 arrival = c + floor(cycle) * float2(17.0, 43.0);
        const float2 h = RgHash(arrival), h2 = RgHash(arrival + 3.7);
        const float dens = density * 0.7 * (la == 0 ? 0.48 * smoothstep(0.15, 0.6, wet) : 0.62);
        const float present = step(h.x, dens) * smoothstep(0.0, 0.12, ph) * (1.0 - smoothstep(0.7, 1.0, ph)) * (1.0 - track);
        [branch] if (present > 0.0) {
            const float r = (0.1 + 0.3 * h.y * h.y) * lerp(0.3, 1.0, smoothstep(0.0, 0.6, ph)) * lerp(0.35, 1.1, smoothstep(0.05, 0.9, wet));
            const float room = min(r * 1.12, 0.48);
            const float2 centre = c + room + RgHash(arrival + 9.1) * (1.0 - 2.0 * room);
            float2 d = RgTurn((g2 - centre) * cellsz, -turn);
            d.y *= d.y > 0.0 ? 0.9 : 1.12;
            const float dl = length(d);
            if (dl <= r * cellsz * 1.5) {
                const float2 h3 = RgHash(arrival + 23.9);
                const float2 u = d / max(dl, 1e-6); // (its rim wanders: waves of 2, 3 and 4 round it)
                const float c2 = u.x * u.x - u.y * u.y, s2 = 2.0 * u.x * u.y;
                const float c3 = u.x * (4.0 * u.x * u.x - 3.0), s3 = u.y * (3.0 - 4.0 * u.y * u.y);
                const float c4 = c2 * c2 - s2 * s2, s4 = 2.0 * s2 * c2;
                const float2 p2 = h3 * 2.0 - 1.0, p3 = h2.yx * 2.0 - 1.0;
                const float wave = (s2 * p2.x + c2 * p2.y) * h3.y + 0.55 * (s3 * p3.x + c3 * p3.y) + 0.3 * (s4 * p2.y - c4 * p3.x);
                d /= max(1.0 + (0.03 + 0.06 * h.y) * wave, 0.4);
                d.y *= lerp(1.0, 0.88, h.y * h.y * h3.x);
                const float3 drop = RgDome(d, min(r * cellsz, dropScale * 0.0015), px);
                if (drop.z * present > best) {
                    best = drop.z * present;
                    slope = drop.xy;
                }
            }
        }
    }
    const float2 mg = RgTurn(q, 0.33) / 0.0028, mc = floor(mg), mh = RgHash(mc + 71.0);
    const float mr = 0.1 + 0.16 * mh.y;
    const float2 at = mc + mr + RgHash(mc + 5.3) * (1.0 - 2.0 * mr);
    const float grain = step(mh.x, wet * 0.25) * (1.0 - smoothstep(mr * 0.6, mr, length(mg - at)));
    const float mist = saturate(lerp(wet * 0.03, grain, smoothstep(0.0015, 0.0006, px)) * (1.0 - track));
    const float film = smoothstep(0.2, 1.0, wet) * 0.7 * (1.0 - track);
    slope += (patches - 0.5) * film * 0.03 * (1.0 - smoothstep(0.003, 0.012, foot)) * facing * facing * (1.0 - best);
    return float4(slope, best, mist);
}
)"
// What is seen from `world` along `dir`: the last drawn scene where that way meets it a few metres on.
R"(
float3 RgBehind(float3 world, float3 dir, float3 sky, float spread) {
    const float3 fallback = sky * lerp(0.35, 1.0, smoothstep(-0.06, 0.04, dir.z));
    if (gMirCfg.w < 0.5 || dot(dir, dir) < 1e-4) return fallback;
    const float4 c = mul(float4(world + normalize(dir) * 6.0, 1.0), gMirVP);
    if (c.w <= 0.05) return fallback;
    const float2 uv = MirrorUv(c);
    const float inside = smoothstep(0.0, 0.06, min(min(uv.x, 1.0 - uv.x), min(uv.y, 1.0 - uv.y)));
    if (inside <= 0.0) return fallback;
    return lerp(fallback, MirrorTap(uv, spread), inside);
}
float4 WindowWeather(VSOut pin) {
    const float3 dpx = ddx(pin.rel), dpy = ddy(pin.rel);
    const float2 uv = pin.uv - float2(gUvOffX, gUvOffY); // (the texture's scroll took all the drops down at once)
    const float2 dux = ddx(uv), duy = ddy(uv);
    const float det = dux.x * duy.y - dux.y * duy.x;
    const float wet = saturate(gOpacity);
    const float3 sky = float3(gCascadeSplits.w, gShadowBias.xy);
    const float3 V = -normalize(pin.rel); // towards the eye
    float3 N = normalize(pin.normal);
    const bool inCab = gPointSample > 0.5;
    if ((dot(N, V) < 0.0) != inCab) N = -N; // the outer side, where the weather is
    if (abs(det) < 1e-12) return float4(0.0, 0.0, 0.0, 0.0);
    const float3 dpdu = (dpx * duy.y - dpy * dux.y) / det, dpdv = (dpy * dux.x - dpx * duy.x) / det;
    const float mu = length(dpdu), mv = length(dpdv);
    if (mu < 1e-6 || mv < 1e-6) return float4(0.0, 0.0, 0.0, 0.0);
    // metres over the pane (in powers of two, so that its triangles share the grid), y down in eighths of a turn: the
    // body rolls on its springs and the drops must not tremble with it
    const float su = exp2(round(log2(mu))), sv = exp2(round(log2(mv)));
    const float2 p = float2(uv.x * su, uv.y * sv);
    float2 down = -float2(dpdu.z / mu, dpdv.z / mv);
    if (length(down) < 0.2) down = float2(0.0, 1.0);
    const float ang = round(atan2(down.y, down.x) / 0.7853982) * 0.7853982;
    down = float2(cos(ang), sin(ang));
    const float2 side = float2(down.y, -down.x);
    const float2 q = float2(dot(p, side), dot(p, down));
    const float3 tu = dpdu / su, tv = dpdv / sv;
    float3 sideW = side.x * tu + side.y * tv;
    sideW = normalize(sideW - N * dot(sideW, N) + 1e-7);
    float3 downW = down.x * tu + down.y * tv;
    downW = downW - N * dot(downW, N) - sideW * dot(downW, sideW);
    downW = downW / max(length(downW), 1e-6);
    const float px = max(sqrt(length(cross(dpx, dpy))), 1e-5);
    const float facing = abs(dot(N, V));
    float3 col = float3(0.0, 0.0, 0.0);
    float a = 0.0;
)"
R"(
    [branch] if (gMaterialMode > 6.5) {
        // settled snow: crystals one by one, then a sheet with a ragged edge; seen from inside it stands against the light
        const float cover = wet * 1.2;
        float flakes = 0.0;
        [unroll] for (int la = 0; la < 2; ++la) {
            const float2 sp = q / (la == 1 ? 0.02 : 0.011) + (float)la * 37.0;
            const float2 h = RgHash(sp), h2 = RgHash(sp + float2(91.0, 13.0));
            const float r = 0.16 + 0.2 * h2.x;
            flakes = max(flakes, step(h2.y, cover * (la == 1 ? 0.85 : 1.15)) *
                                 (1.0 - smoothstep(r * 0.55, r, length(frac(sp) - (0.25 + 0.5 * h)))) * (0.6 + 0.4 * h.x));
        }
        const float lumps = RgPatches(q / 0.045).x * 0.65 + RgPatches(q / 0.012 + 7.0).x * 0.35;
        const float c = cover * (0.7 + 0.6 * lumps) * (cover > 0.0 ? 1.0 : 0.0);
        a = clamp(max(flakes * 0.92, smoothstep(0.5, 1.2, c) * 0.75 + smoothstep(1.0, 1.7, c) * 0.22), 0.0, 0.97) * smoothstep(0.0, 0.02, wet);
        const float luma = dot(sky, float3(0.3, 0.59, 0.11));
        col = lerp(luma.xxx, sky, 0.5) * (inCab ? 0.72 : 1.12) * (0.92 + 0.12 * lumps);
    } else if (wet > 0.01) {
        const float3 air = -float3(gHighlightR, gHighlightG, 0.0);
        const float4 w = RgWater(q, wet, px, max(length(dpx), length(dpy)), facing, float2(dot(air, sideW), dot(air, downW)), abs(dot(air, N)), abs(N.z));
        const float3 gn = normalize(N * sqrt(max(1.0 - dot(w.xy, w.xy), 0.02)) + sideW * w.x + downW * w.y);
        // through the drop: a strong lens, the street small and upside down in it
        float3 d = float3(0.0, 0.0, 0.0);
        if (!inCab) {
            const float3 t1 = refract(-V, gn, 1.0 / 1.333);
            if (dot(t1, t1) > 1e-4) d = refract(normalize(t1), N, 1.333);
        } else {
            const float3 t1 = refract(-V, -N, 1.0 / 1.333);
            if (dot(t1, t1) > 1e-4) d = refract(normalize(t1), -gn, 1.333);
        }
        const bool trapped = dot(d, d) < 1e-4;
        const float3 refl = sky * lerp(0.45, 1.0, saturate(reflect(-V, gn).z * 2.0 + 0.5));
        const float cosv = saturate(abs(dot(gn, V)));
        const float f = inCab ? 0.02 : 0.02 + 0.98 * pow(1.0 - cosv, 5.0);
        const float3 seen = trapped ? refl * 0.3 : RgBehind(pin.worldPos, d, sky, 1.0 + 3.0 * wet);
        col = (trapped ? seen : seen * 0.96 * (1.0 - f)) + refl * f;
        const float3 L = normalize(gSunDir);
        if (!inCab) col += gSunColor * pow(saturate(dot(reflect(-V, gn), L)), 900.0) * f * 20.0;
        if (!trapped) col += gSunColor * pow(saturate(dot(normalize(d), L)), 60.0) * 0.6;
        const float ad = w.z * 0.94, am = w.w * (1.0 - ad);
        a = ad + am;
        col = (saturate(col) * ad + seen * am) / max(a, 1e-4);
    }
)"
// The mist on the inner side: cold low down and towards the frames, in patches of a hand's breadth; what is behind it
// is only a blur of light. The defroster clears the windscreen from patch to patch.
R"(
    [branch] if (gEnvStrength > 0.5 && abs(N.z) < 0.85) {
        const uint fp = (uint)(gEnvStrength + 0.5);
        const float along = dot(N.xy, float2(sin(gHighlightB), cos(gHighlightB))) / max(length(N.xy), 1e-3);
        const bool front = along > 0.6;
        float f = (float)(front ? fp & 255u : along < -0.6 ? (fp >> 16) & 255u : (fp >> 8) & 255u) / 255.0;
        const float2 pt = RgPatches(q * 7.0 + 11.0), fine = RgPatches(q * 31.0 + 5.0);
        f *= 0.72 + 0.34 * pt.x + 0.12 * fine.x;
        if (front) f *= 1.0 - smoothstep(0.0, 0.5, gHighlightAmount * 1.5 - 0.75 * pt.y - 0.25 * fine.y);
        f = saturate(f) * 0.93;
        if (f > 0.003) {
            const float3 blur = RgBehind(pin.worldPos, -V, sky, 42.0);
            const float3 milk = lerp(blur, sky * 0.82, 0.42);
            if (inCab) { // (nearer the eye than the drops outside)
                const float at = f + a * (1.0 - f);
                col = (milk * f + col * a * (1.0 - f)) / max(at, 1e-4);
                a = at;
            } else {
                const float at = a + f * (1.0 - a);
                col = (col * a + milk * f * (1.0 - a)) / max(at, 1e-4);
                a = at;
            }
        }
    }
    return float4(saturate(col), saturate(a));
}
)"
