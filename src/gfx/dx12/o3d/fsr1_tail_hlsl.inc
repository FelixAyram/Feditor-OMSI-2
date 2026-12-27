// After AMD's ffx_fsr1.h: the enlarging pass, and the sharpening Grade asks for.
R"(
float4 PSEasu(VO i) : SV_Target {
    AU4 c0, c1, c2, c3;
    FsrEasuCon(c0, c1, c2, c3, k0.x, k0.y, k0.z, k0.w, k1.x, k1.y);
    AF3 c;
    FsrEasuF(c, AU2(i.pos.xy), c0, c1, c2, c3);
    return float4(c, 1.0);
}
float3 Rcas(float2 pos, float amount) { // 0..1 -> AMD's 2..0 stops
    AU4 con;
    FsrRcasCon(con, 2.0 - 2.0 * amount);
    AF3 c;
    FsrRcasF(c.r, c.g, c.b, AU2(clamp(pos, 1.0, k4.zw - 1.5)), con); // (its four neighbours have to be there)
    return c;
}
)"
