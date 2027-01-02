use super::*;

pub fn rig() -> Rig {
    let two = |x: f32, y: f32, z: f32| [Vec3::new(-x, y, z), Vec3::new(x, y, z)];
    Rig {
        hip: two(0.09, 0.0, 0.93), knee: two(0.1, 0.01, 0.5), ankle: two(0.1, -0.03, 0.08), shoulder: two(0.17, -0.02, 1.43), elbow: two(0.44, -0.03, 1.43), wrist: two(0.69, -0.02, 1.43),
        waist: Vec3::new(0.0, 0.0, 1.05), neck: Vec3::new(0.0, -0.03, 1.5), head_pivot: Vec3::new(0.0, 0.0, 1.5), pelvis: Vec3::new(0.0, 0.0, 0.93),
        thigh: 0.43, shin: 0.43, upper_arm: 0.27, forearm: 0.25, sole: 0.0, ankle_h: 0.08, heel: -0.07, ball: 0.12, toe: 0.19, ball_h: 0.022, head_top: 1.75, seat_lift: 0.1, scale: 1.0, walk_step: 0.7, arm_swing: 1.0, hip_sway: 1.0,
    }
}

fn ours() -> std::path::PathBuf {
    Path::new(env!("CARGO_MANIFEST_DIR")).join("../../assets/animaciones/feditor.glb")
}

fn soles(r: &Rig, b: &Bones, s: usize) -> [Vec3; 2] {
    [r.heel, r.toe].map(|y| b[13 + s].transform_point3(r.ankle[s] + Vec3::new(0.0, y, -r.ankle_h)))
}

/// Everything hangs together and stands on the ground, with every clip that comes with the editor.
#[test]
fn our_own_clips_fit_a_figure() {
    let f = read::file(&ours()).unwrap();
    let r = rig();
    for m in &f.motions {
        let c = Clip::new(&f.skeleton, m).unwrap_or_else(|| panic!("{}", m.name));
        for k in 0..40 {
            let q = c.at(k as f32 / 40.0);
            let b = whole(&r, &q);
            assert!(b.iter().all(|b| b.is_finite()));
            let near = |a: Vec3, b: Vec3| assert!((a - b).length() < 1e-3, "{} {a} {b}", m.name);
            for s in 0..2 {
                near(b[8].transform_point3(r.hip[s]), b[s].transform_point3(r.hip[s]));
                near(b[s].transform_point3(r.knee[s]), b[2 + s].transform_point3(r.knee[s]));
                near(b[2 + s].transform_point3(r.ankle[s]), b[13 + s].transform_point3(r.ankle[s]));
                near(b[9].transform_point3(r.shoulder[s]), b[4 + s].transform_point3(r.shoulder[s]));
                near(b[4 + s].transform_point3(r.elbow[s]), b[6 + s].transform_point3(r.elbow[s]));
            }
            let low = (0..2).flat_map(|s| soles(&r, &b, s)).map(|p| p.z).fold(f32::MAX, f32::min);
            assert!(low > -1e-3, "{}: {low}", m.name);
        }
    }
}

/// The clip has the same foot ahead as the game's own walk, and the foot on the ground goes back as fast as the walker goes on.
#[test]
fn the_steps_are_the_games() {
    let f = read::file(&ours()).unwrap();
    let r = rig();
    let m = f.motions.iter().find(|m| meant(&m.name) == Act::Walk as i32).unwrap();
    let c = Clip::new(&f.skeleton, m).unwrap();
    let apart = |p: f32| {
        let b = whole(&r, &c.walking(p, stride(&r, Act::Walk, 1.2)));
        b[13 + 1].transform_point3(r.ankle[1]).y - b[13].transform_point3(r.ankle[0]).y
    };
    let v: Vec<f32> = (0..32).map(|k| apart(k as f32 / 32.0)).collect();
    let (n, at) = beat(&v);
    assert_eq!(n, 1.0);
    let off = (at - ahead_at() + 0.5).rem_euclid(1.0) - 0.5;
    assert!(off.abs() < 0.04, "{off}");
    let most = v.iter().fold(0f32, |m, a| m.max(a.abs()));
    assert!((0.55..0.85).contains(&most), "{most}");
}

#[test]
fn a_bvh_is_read_and_a_wrong_file_is_refused() {
    let d = std::env::temp_dir().join(format!("feditor_clips_{}", std::process::id()));
    std::fs::create_dir_all(&d).unwrap();
    let limb = |side: &str, x: f32, names: [&str; 3], drop: f32| {
        format!("JOINT {side}{} {{ OFFSET {x} 0 0 CHANNELS 3 Zrotation Xrotation Yrotation JOINT {side}{} {{ OFFSET 0 {drop} 0 CHANNELS 3 Zrotation Xrotation Yrotation JOINT {side}{} {{ OFFSET 0 {drop} 0 CHANNELS 3 Zrotation Xrotation Yrotation End Site {{ OFFSET 0 0 10 }} }} }} }}\n", names[0], names[1], names[2])
    };
    let arms = |s: &str, x: f32| limb(s, x, ["Arm", "ForeArm", "Hand"], -25.0);
    let legs = |s: &str, x: f32| limb(s, x, ["UpLeg", "Leg", "Foot"], -42.0);
    let text = format!(
        "HIERARCHY\nROOT Hips {{ OFFSET 0 0 0 CHANNELS 6 Xposition Yposition Zposition Zrotation Xrotation Yrotation\n{}{}JOINT Spine {{ OFFSET 0 50 0 CHANNELS 3 Zrotation Xrotation Yrotation\n{}{}JOINT Neck {{ OFFSET 0 8 0 CHANNELS 3 Zrotation Xrotation Yrotation JOINT Head {{ OFFSET 0 8 0 CHANNELS 3 Zrotation Xrotation Yrotation End Site {{ OFFSET 0 10 0 }} }} }} }} }}\nMOTION\nFrames: 3\nFrame Time: 0.0333333\n",
        legs("Left", 9.0), legs("Right", -9.0), arms("Left", 17.0), arms("Right", -17.0)
    );
    let n = text.matches("CHANNELS 3").count() * 3 + 6;
    let rows = (0..3).map(|_| format!("0 92 0{}", " 0".repeat(n - 3))).collect::<Vec<_>>().join("\n");
    let p = d.join("Waving.bvh");
    std::fs::write(&p, text + &rows).unwrap();
    let f = read::file(&p).unwrap();
    assert_eq!(f.motions[0].name, "Waving");
    let c = Clip::new(&f.skeleton, &f.motions[0]).unwrap();
    let m = c.at(0.0);
    assert!(m.up.abs_diff_eq(Vec3::Z, 1e-3) && m.hips.abs_diff_eq(Vec3::X, 1e-3) && m.arm[1][0].abs_diff_eq(Vec3::NEG_Z, 1e-3), "{m:?}");
    for (name, what) in [("a.bvh", &b"HIERARCHY ROOT"[..]), ("a.glb", b"glTF\x02\0\0\0"), ("a.fbx", b"Kaydara FBX Binary"), ("a.txt", b"")] {
        std::fs::write(d.join(name), what).unwrap();
        assert!(read::file(&d.join(name)).is_err(), "{name}");
    }
    let _ = std::fs::remove_dir_all(&d);
}

#[test]
fn a_name_says_what_it_is_for() {
    for (n, a) in [("Walk_Loop", 0), ("Jog_Fwd_Loop", 1), ("Idle_Loop", 2), ("Sitting_Idle_Loop", 3), ("Idle_Talking_Loop", 4), ("Idle_TalkingPhone_Loop", 5), ("Waving", 6), ("Fixing_Kneeling", 7), ("Walk_Carry_Loop", 8), ("Sitting_Enter", -1), ("Dance_Loop", -1)] {
        assert_eq!(meant(n), a, "{n}");
    }
}

/// To look at: FEDITOR_CLIPS_OUT=<file>, FEDITOR_CLIPS_IN=<a file of animations>. Joints of every clip at eight moments.
#[test]
fn clips_drawn() {
    let Some(out) = std::env::var_os("FEDITOR_CLIPS_OUT") else { return };
    use std::fmt::Write;
    let f = read::file(&std::env::var_os("FEDITOR_CLIPS_IN").map_or(ours(), Into::into)).unwrap();
    let (r, mut t) = (rig(), String::new());
    for m in &f.motions {
        let c = Clip::new(&f.skeleton, m).unwrap();
        writeln!(t, "# {} {} {:.2} {:.2} {:.2}", m.name, c.strides, c.first, c.step, c.seconds).unwrap();
        for k in 0..8 {
            let b = whole(&r, &c.at(k as f32 / 8.0));
            let mut p = vec![b[8].transform_point3(r.pelvis), b[9].transform_point3(r.waist), b[9].transform_point3(r.neck), b[10].transform_point3(r.head_pivot + Vec3::Z * 0.2), b[10].transform_point3(r.head_pivot + Vec3::new(0.0, 0.13, 0.12))];
            for s in 0..2 {
                p.extend([b[4 + s].transform_point3(r.shoulder[s]), b[6 + s].transform_point3(r.elbow[s]), b[11 + s].transform_point3(r.wrist[s]), b[11 + s].transform_point3(r.wrist[s] + (r.wrist[s] - r.elbow[s]) * 0.6), b[11 + s].transform_point3(r.wrist[s] - Vec3::Z * 0.08)]);
                p.extend([b[s].transform_point3(r.hip[s]), b[2 + s].transform_point3(r.knee[s]), b[13 + s].transform_point3(r.ankle[s])]);
                p.extend(soles(&r, &b, s));
            }
            writeln!(t, "{}", p.iter().map(|p| format!("{:.3} {:.3} {:.3}", p.x, p.y, p.z)).collect::<Vec<_>>().join(" ")).unwrap();
        }
    }
    std::fs::write(out, t).unwrap();
}

/// One figure's bones, the game's way and from a clip, by the clock.
#[test]
#[ignore = "a measurement"]
fn bench_bones() {
    use omsi_sim::human_omsi::{AnimInput, OmsiAnim};
    let f = read::file(&ours()).unwrap();
    let r = rig();
    let m = f.motions.iter().find(|m| meant(&m.name) == Act::Walk as i32).unwrap();
    let c = Clip::new(&f.skeleton, m).unwrap();
    let dir = std::env::temp_dir().join(format!("feditor-bones-{}", std::process::id()));
    std::fs::create_dir_all(&dir).unwrap();
    std::fs::write(dir.join("person.hum"), "[model]\nmodel.cfg\n").unwrap();
    std::fs::write(dir.join("model.cfg"), "").unwrap();
    let ty = omsi_sim::human::HumanType::load(&dir.join("person.hum")).unwrap();
    std::fs::remove_dir_all(&dir).unwrap();
    const N: usize = 200_000;
    let t = std::time::Instant::now();
    for k in 0..N {
        let mut a = OmsiAnim::default();
        a.phase = k as f32 * 0.01 % 2.0;
        let inp = AnimInput { room_height: 50.0, dt_ms: 16.0, kind: 1, speed: 1.2, ..Default::default() };
        a.advance(&ty.omsi, &inp);
        std::hint::black_box(omsi_sim::human::slots_from_omsi(&a.bones(&ty.omsi)));
    }
    println!("BENCH bones omsi: {:.3}us", t.elapsed().as_secs_f64() * 1e6 / N as f64);
    let t = std::time::Instant::now();
    for k in 0..N {
        std::hint::black_box(whole(&r, &c.walking(k as f32 * 0.005 % 1.0, stride(&r, Act::Walk, 1.2))));
    }
    println!("BENCH bones clip: {:.3}us", t.elapsed().as_secs_f64() * 1e6 / N as f64);
}
