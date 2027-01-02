/* C ABI of ffi/omsi_vehicle_ffi: openOMSI's own vehicle simulation (scripts, rigid body,
 * gearbox, sound, auto-start) driving the editor's bus. openOMSI is used unmodified from
 * third_party/openOMSI (https://github.com/openOMSI-org/openOMSI), GNU AGPL-3.0; see NOTICE.md.
 * World frame: x east, y north, z up (editor metres); headings in degrees clockwise from north. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct OoBus OoBus;

typedef void (*OoLogFn)(int32_t level /*0 info, 1 warn, 2 error*/, const char* msg);
typedef int32_t (*OoGroundFn)(void* user, double x, double y, double* out_z);

typedef struct OoBox {
    double cx, cy;         /* centre */
    double half_x, half_y; /* across / along the heading */
    double heading;        /* radians, clockwise from north */
    double z0, z1;         /* height range */
    int64_t id;            /* map object id */
    float pole_mass_t;     /* [crashmode_pole] mass (t), 0 = a solid obstacle */
    float pole_load_kn;    /* [crashmode_pole] break load (kN) */
} OoBox;

typedef struct OoStatus {
    float speed_kmh;
    float engine_rpm;
    int32_t engine_running;
    int32_t power_on;
    int32_t autostart_running;
    int32_t voices;
    int32_t audio_ok;
    float throttle;
    float brake;
    float steering;
} OoStatus;

int32_t oo_init(const char* omsi_root, OoLogFn log_fn);
OoBus* oo_spawn(const char* bus_path, double x, double y, double z, double heading_deg);
void oo_despawn(OoBus* bus);
void oo_set_ground(OoBus* bus, OoGroundFn fn, void* user);
void oo_set_obstacles(OoBus* bus, const OoBox* boxes, size_t n);
/* faces the tyres cannot climb (kerbs, steps of the ground) stop the bus like walls: 1 on, 0 off */
void oo_set_wheel_walls(OoBus* bus, int32_t on);
// The bus's own shape from its meshes for its collisions (0: its file's box); how many outlines, 0 = none could be made.
int32_t oo_set_precise_collision(OoBus* bus, int32_t on);
size_t oo_precise_lines(OoBus* bus, float* out, size_t cap); // 6 floats a line, the bus's frame
void oo_set_crash_damage(OoBus* bus, int32_t on);
int32_t oo_repair(OoBus* bus);

/* Volume wheels (ffi wheels.rs, openOMSI rigid/volume.rs): each wheel a cylinder that feels the ground at many
 * points. Setup of one wheel, metres unless said; 0 in radius / rim / width = from the bus's files. */
typedef struct OoWheelSetup {
    float radius, rim, width;
    float gap;             /* between twin tyres; -1 a single tyre, -2 from the axle's widths */
    float dx, dy, dz;      /* the hub against the file's place: right, forward, up */
    float up, down;        /* travel from the resting height */
    float stiffness, damping; /* factors on the file's spring and damper */
    float bar;             /* anti-roll bar, share of the spring's rate */
    float psi, psi_nominal;
    float grip;            /* factor on the road's */
} OoWheelSetup;
typedef struct OoWheelState {
    double hub[3], point[3]; /* world: the hub, where the ground pushes */
    float fwd[3], right[3], normal[3];
    float radius, stand, rim, width, gap; /* unloaded radius, hub over the road at rest */
    float load, rest_load; /* N */
    float flat;            /* how far the tyre is pressed in (m) */
    float travel, up, down; /* from the resting height, + into the arch, and its ends */
    float pressure;        /* against the nominal one */
    float slip, slip_angle, f_lat, f_long;
    int32_t on_ground, driven, axle, side, dots;
} OoWheelState;
int32_t oo_volume_wheels(OoBus* bus, int32_t on); /* returns the wheels that have them */
int32_t oo_wheel_strips(OoBus* bus, int32_t on); /* the whole tread in strips, after oo_volume_wheels; returns 1 when on */
int32_t oo_wheel_count(OoBus* bus);
int32_t oo_wheel_setup_get(OoBus* bus, int32_t i, OoWheelSetup* out);
int32_t oo_wheel_setup_set(OoBus* bus, int32_t i, const OoWheelSetup* setup);
int32_t oo_wheel_state(OoBus* bus, int32_t i, OoWheelState* out);
size_t oo_wheel_dots(OoBus* bus, int32_t i, float* out, size_t cap); /* x y z against the hub, N */
/* a kerb at its flank: m pressed in, N out, N along, N up, x y z against the hub, side (-1 left, 1 right); returns 1 while touched */
int32_t oo_wheel_flank(OoBus* bus, int32_t i, float* out8);
/* bends a drawn tyre (tread radius drawn) over the ground the physics has it on; n points of 3 floats in the wheel's
   frame (right, ahead, up, from the hub); returns 1 when any moved */
int32_t oo_wheel_bend(OoBus* bus, int32_t i, float drawn, float* points, size_t n);
/* the tyres' own sounds (ffi tyre_sound.rs), before every oo_tick: on, how loud 0..1, the ear inside the bus 0..1 and how open that is.
   A wheel's ground when known: OMSI's [surface] number (8 metal, 9 wood, 10 paving slabs, 11 a grate or a lid), how coarse and how pitted 0..1 */
void oo_tyre_sound(OoBus* bus, int32_t on, float volume, float cabin, float open);
void oo_tyre_surface(OoBus* bus, int32_t i, int32_t kind, float coarse, float holes);
int32_t oo_tyre_state(OoBus* bus, int32_t i, float* temperature, int32_t* sounds); /* 0: no such wheel */
/* the ground at (x, y): the highest face at or under top (returns 1) and the lowest one over it (2; both: 3), called from
   the physics thread; null takes it back (thread ended first) */
typedef int32_t (*OoSharedGroundFn)(void* user, double x, double y, double top, double* out_below, double* out_above);
void oo_set_shared_ground(OoBus* bus, OoSharedGroundFn fn, void* user);
void oo_ground_changed(OoBus* bus);
void oo_set_physics_thread(OoBus* bus, int32_t on);
void oo_physics_hold(OoBus* bus, int32_t on);
float oo_physics_cost(OoBus* bus); /* us a step on its thread, 0 = stepped with the picture */

void oo_key(OoBus* bus, const char* action, int32_t pressed);
/* what the switch of a [mouseevent] is, in words (lang: "es", "en"...); the length, 0: none */
size_t oo_control_name(const char* event, const char* lang, char* out, size_t cap);
void oo_autostart(OoBus* bus);
/* the player's bus on the map of map_dir: its depot file (.hof) and a destination on its signs (line / terminus
 * texture id when given, else the depot's first terminus); 1 when a depot file was found */
int32_t oo_bus_set_depot(OoBus* bus, const char* map_dir, const char* line, const char* terminus);
/* looks for that file and remembers where it is, for oo_bus_set_depot not to look (any thread; it may take a minute on a
 * hard disk with hundreds of bus folders); 1 when there is one */
int32_t oo_find_depot(const char* map_dir, const char* bus_path);
void oo_tick(OoBus* bus, float dt, float listener_x, float listener_y, float listener_z, float fwd_x, float fwd_y,
             float fwd_z);
int32_t oo_body_matrix(OoBus* bus, float* out16); /* DirectXMath row-vector matrix, row-major */
int32_t oo_pose(OoBus* bus, double* out6);        /* x y z heading pitch bank */
/* puts the bus at x y z / heading, standing (carried like an object in the editor) */
int32_t oo_teleport(OoBus* bus, double x, double y, double z, double heading_deg);
/* a train or tram: 0 no, 1 yes, 2 yes and it stands on a track. oo_rail_tracks: the tracks around it in place of those
 * from before, ids = owner id, path, number of points of each, pts = x y z of every point one after the other */
int32_t oo_is_rail(OoBus* bus);
int32_t oo_rail_tracks(OoBus* bus, const int64_t* ids, size_t n, const float* pts);
int32_t oo_var_slot(OoBus* bus, const char* name);
float oo_var_at(OoBus* bus, int32_t slot);
float oo_var(OoBus* bus, const char* name, float fallback);
int32_t oo_set_var(OoBus* bus, const char* name, float value);
/* how worn it is: shares of its pull and brakes (1 as new), the gearbox's howl 0..1, dry: nothing left to drive on */
void oo_set_wear(OoBus* bus, float power, float brakes, float gears, int32_t dry);
/* repaints: how many, the name of k (k < 0: the one on), put the one named on (-1: none of that name) */
int32_t oo_paint_count(OoBus* bus);
size_t oo_paint_name(OoBus* bus, int32_t k, char* buf, size_t cap);
int32_t oo_set_paint(OoBus* bus, const char* name);
/* the weather its scripts read: PrecipType 0/1/2, PrecipRate 0..1, StreetCond 0 dry .. 1 wet .. 2 snow */
int32_t oo_set_weather(OoBus* bus, float precip_type, float precip_rate, float street_cond);
/* the map's time of day (s since midnight), the Time of its scripts: the clocks on its displays */
int32_t oo_set_time(OoBus* bus, double seconds);
/* the water each of its wheels stands in, 3 floats each: how fast it flows (x, y; world, m/s), how deep it is (m); in the
   order of oo_wheel_state, then oo_section_wheels; count: wheels, 0: dry. Holds that wheel back, takes some of its grip at
   speed; deep water lifts the vehicle, a current takes it along */
void oo_set_water(OoBus* bus, const float* water, int32_t count);
/* the wheels of the sections behind it, 4 floats each: the lowest point of the tyre (world) and half its width; how many */
int32_t oo_section_wheels(OoBus* bus, float* out, int32_t cap);
/* The rain's water on the streets (ffi street_water.rs): a square of n x n cells (n a multiple of 16, 64..512) that one
   thread steps. cx, cy: its south-west corner in cells from the world's origin. */
typedef struct OoWater OoWater;
typedef struct OoWaterWheel { /* a wheel's way since the last step (world, m), its half width, lowest point, m/s */
    float x0, y0, x1, y1, half, bottom, speed;
} OoWaterWheel;
OoWater* oo_water_create(int32_t n, float cell);
void oo_water_destroy(OoWater* w);
int32_t oo_water_size(OoWater* w);
void oo_water_place(OoWater* w, int64_t cx, int64_t cy, int32_t flood);
void oo_water_forget(OoWater* w, float x0, float y0, float x1, float y1); /* the ground there is asked for again */
size_t oo_water_missing(OoWater* w, int32_t* out, size_t cap); /* the cells whose ground is wanted (y * n + x) */
/* their heights (NaN: nothing there) and what they are: 1 road, 2 under a roof, 4 marked with puddles */
void oo_water_ground(OoWater* w, const int32_t* cells, const float* z, const uint8_t* kinds, size_t count);
void oo_water_wheels(OoWater* w, const OoWaterWheel* wheels, size_t count);
void oo_water_step(OoWater* w, float dt, float rain); /* rain 0..1 */
/* n * (n + 1) * 4 floats (HelloO3dRenderer::StreetWaterPicture); returns the blocks with a surface */
size_t oo_water_picture(OoWater* w, float* texels, size_t floats, uint16_t* blocks, size_t cap, float* deepest, double* volume);
/* how fast it goes (x, y; m/s) in each of (n / 4) x (n / 4) squares, row after row; returns how many */
size_t oo_water_flow(OoWater* w, float* out, size_t floats);
/* the air outside, deg C: for the buses spawned from now on / for this one (with the wind, m/s world) */
void oo_set_ambient(float temp, float dew_point);
int32_t oo_set_air(OoBus* bus, float temp, float dew_point, float wind_x, float wind_y);
/* steps the cabin's air; out4: the mist's optical depth on windscreen, sides, rear, and the defroster's share 0..1 */
int32_t oo_cabin_air(OoBus* bus, float dt, int32_t riders, float* out4);
int32_t oo_status(OoBus* bus, OoStatus* out);
/* meshes as openOMSI poses them (LOD 0, model.cfg order) */
int32_t oo_mesh_count(OoBus* bus); /* the front section's meshes, then each coupled section's */
int32_t oo_section_count(OoBus* bus);  /* sections coupled behind the bus (articulated, trailers) */
/* its body as oo_body_matrix, and its [boundingbox]: width length height, centre x y z. 0: no such section, no box */
int32_t oo_section_body(OoBus* bus, int32_t s, float* out16, float* box6);
int32_t oo_section_info(OoBus* bus, int32_t s, char* bus_path, size_t cap, int32_t* first_mesh, int32_t* mesh_count);

/* AI road traffic (openOMSI TrafficSim): the editor hands over lanes (its own paths, world frame) */
typedef struct OoTraffic OoTraffic;
typedef struct OoLaneDesc {
    int32_t kind; /* 0 street 1 sidewalk 2 rail 3 air */
    float width;
    float speed_limit_kmh; /* 0 = the default */
    float density;
    int32_t no_cars, rule_bus, rule_trucks, no_overtaking;
    int32_t turn;   /* 0 none, 1 left, 2 right */
    float priority; /* < 0 = the default */
    int32_t source; /* 1 spline, 2 object */
    int32_t tile_x, tile_y;
    int64_t id;
    int32_t path;
    int32_t reversed;
    int64_t light_object; /* crossing whose light program holds the lane's light, -1 none */
    int32_t light_index;
    int32_t n_points;
    /* [rule] trafficdensity per AI group: n_groups (group, value) float pairs from pair group_first of `groups` */
    int32_t n_groups;
    int32_t group_first;
    float offset;             /* spline lane: lateral offset from the spline's middle (.sli path lateral) */
    int32_t crossing_problem; /* object path [crossingproblem] */
} OoLaneDesc;
/* left_hand: 1 forces driving on the left, 0 as the map says (its [LHT], feditor_recorrido.txt) */
OoTraffic* oo_traffic_create(const char* map_dir, int32_t target, float spawn_radius, int32_t left_hand);
void oo_traffic_destroy(OoTraffic* t);
void oo_traffic_set_target(OoTraffic* t, int32_t target, float spawn_radius);
void oo_traffic_set_ground(OoTraffic* t, OoGroundFn fn, void* user);
/* index of the crossing's light program, -1 it has none, -2 its .sco is still being read (ask again) */
int32_t oo_traffic_light_program(OoTraffic* t, int64_t object_id, const char* sco_path);
int32_t oo_traffic_add_lanes(OoTraffic* t, const OoLaneDesc* lanes, size_t n, const float* pts, const float* groups);
/* an edited / deleted spline (source 1) or object (2): its lanes leave the network (then add the new ones) */
int32_t oo_traffic_retire_owner(OoTraffic* t, int64_t id, int32_t source);
void oo_traffic_tick(OoTraffic* t, float dt, double cx, double cy, double cz, double fx, double fy, const double* player7,
                     float day_hour);
int32_t oo_traffic_lane_count(OoTraffic* t);
int32_t oo_traffic_car_count(OoTraffic* t);
int32_t oo_traffic_car(OoTraffic* t, int32_t i, uint64_t* id, int32_t* mesh_count);
size_t oo_traffic_car_part_file(OoTraffic* t, int32_t i, int32_t k, char* buf, size_t cap);
int32_t oo_traffic_car_mesh_part(OoTraffic* t, int32_t i, int32_t k); /* 0 the vehicle in front, 1.. its trailers / coaches, -1 none */
/* the trailers / coaches of car i, 5 floats each (x, y, z, and the way it points: x, y), `cap` of them at most; how many */
int32_t oo_traffic_car_tail(OoTraffic* t, int32_t i, float* out, int32_t cap);
/* car i's body and each of its trailers in the world, 16 floats each, `cap` at most; how many */
int32_t oo_traffic_car_parts(OoTraffic* t, int32_t i, float* out, int32_t cap);
/* mesh k of car i in the frame of its part (oo_traffic_car_mesh_part): 0 none, 1 shown, 2 hidden */
int32_t oo_traffic_car_mesh_local(OoTraffic* t, int32_t i, int32_t k, float* out16);
/* whether car `id`'s meshes are due in this step, the `turn`th: `away` m off, within near_m always, further off down to
   every `every`th time, not seen hardly ever (close: a mirror or its shadow may show it) */
int32_t oo_traffic_meshes_due(OoTraffic* t, uint64_t id, uint32_t turn, float away, float near_m, uint32_t every, int32_t seen, int32_t close);
/* who drives car `id`, 0..1 each: patience, hurry, kindness, attention, boldness, and how fed up he is; 0: nobody */
int32_t oo_traffic_car_driver(OoTraffic* t, uint64_t id, float* out6);
/* what he is out for: 0 nothing of his own, 1 work, 2 home, 3 school, 4 shopping, 5 delivering, 6 a taxi's fares, 7 an
   evening out, 8 looks for a place with a flat tyre, 9 changes the wheel, 10 waits for help, 11 comes to help,
   12 tows a car, 13 is towed; out2 (may
   be null): late for it, there already */
int32_t oo_traffic_car_errand(OoTraffic* t, uint64_t id, int32_t* out2);
/* how hard it rains (0..1; snow counts as 1): the cars go slower and keep further apart */
void oo_traffic_set_rain(OoTraffic* t, float rain);
/* The drivers' manners towards your bus: 1 they back up only when the horn asks them, 2 they flash their headlights
   when they wait for it, 4 whoever is across its way drives on out of it instead of braking there. */
void oo_traffic_set_manners(OoTraffic* t, int32_t bits);
/* where deep water lies on the streets, n times x, y, height of its surface, depth (m), instead of the last call's: the
   cars slow down for it */
void oo_traffic_set_deep(OoTraffic* t, const float* spots, size_t n);
/* how many of a hundred cars get a flat tyre (0..20) */
void oo_traffic_set_flats(OoTraffic* t, float pct);
/* the player's own breakdown truck. A car for him within `radius` m of x, y (not `near_` m or less from it): one that
   has broken down there, else one put there; its id, 0 none (ask again). out4: x, y, z, the way it faces (deg) */
uint64_t oo_traffic_tow_call(OoTraffic* t, double x, double y, double radius, double near_, double* out4);
/* where his hook is and the way that faces (deg), before each step; on 0: he has none */
void oo_traffic_tow_hook(OoTraffic* t, int32_t on, double x, double y, double heading);
/* the car onto its cable (1: it is) */
int32_t oo_traffic_tow_start(OoTraffic* t, uint64_t id);
/* through with it: 0 he does not come, 1 delivered (gone once nobody sees it) */
void oo_traffic_tow_end(OoTraffic* t, uint64_t id, int32_t delivered);
/* 0 gone, 1 waits, 2 the hook would take it now, 3 on the cable, 4 on the hook and up; out8: x, y, z, the way it faces
   (deg), from its middle to its nose, metres of cable, lifted 0..1, speed (m/s) */
int32_t oo_traffic_tow_state(OoTraffic* t, uint64_t id, double* out8);
/* how high the picture is (pixels): the two-wheelers' level of detail goes by their size on the screen */
void oo_traffic_set_screen(OoTraffic* t, float height_px);
/* The traffic between two of its steps (traffic_smooth.rs): each step's places go in with their moment on the traffic's
   clock (s), each picture asks for those of a moment a little back that lies between two of them. No traffic is touched:
   the main thread's own. */
typedef struct OoSmooth OoSmooth;
OoSmooth* oo_smooth_create(void);
void oo_smooth_destroy(OoSmooth* s);
void oo_smooth_clear(OoSmooth* s);
void oo_smooth_arrived(OoSmooth* s, double now, double covers); /* a step is there that brings the traffic to `covers` */
void oo_smooth_push(OoSmooth* s, double t, uint64_t id, const float* parts, int32_t n); /* oo_traffic_car_parts at `t` */
double oo_smooth_step(OoSmooth* s, double now, double dt); /* the next picture, dt after the last: the moment it shows */
int32_t oo_smooth_pose(OoSmooth* s, uint64_t id, float* out, int32_t cap); /* its parts then; how many, 0 not known */
void oo_smooth_forget(OoSmooth* s, uint64_t id);
/* a wheel or a door k (0..1) of the way from a to b, about the axis it turned about (16 floats each) */
void oo_smooth_mesh(const float* a, const float* b, float k, float* out);
size_t oo_traffic_car_mesh_file(OoTraffic* t, int32_t i, int32_t k, char* buf, size_t cap);
int32_t oo_traffic_car_mesh_world(OoTraffic* t, int32_t i, int32_t k, float* out16); /* 0 none, 1 shown, 2 hidden */
/* [CTC] paint of mesh k's part of car i: "<default texture, lower case>	<file>
" lines (openOMSI scheme_substitutions); SIZE_MAX while its files are still being looked for (ask again) */
size_t oo_traffic_car_paint(OoTraffic* t, int32_t i, int32_t k, char* buf, size_t cap);
size_t oo_traffic_stats(OoTraffic* t, char* buf, size_t cap);
void oo_traffic_set_bus(OoTraffic* t, OoBus* bus); /* player bus + trailers as obstacles; null clears */
float oo_traffic_car_var(OoTraffic* t, int32_t i, const char* name, float fallback);
/* night (street lights on): every AI car gets AI_Light = 1 (head / tail lamps, night maps, coronas) */
void oo_traffic_set_night(OoTraffic* t, int32_t night);
/* the text a [texttexture] field of car i shows now (its script string: line, destination, plate), UTF-8 */
size_t oo_traffic_car_texttex_string(OoTraffic* t, int32_t i, const char* field, char* buf, size_t cap);
/* takes the car of id `id` off the road (editor delete); 1 when it was on it */
int32_t oo_traffic_remove_car(OoTraffic* t, uint64_t id);
/* lit [light_enh]/[light_enh_2] lamps, 10 floats each: x y z, dir x y z (0: omni), r g b, size*level */
size_t oo_traffic_lamps(OoTraffic* t, double cx, double cy, double radius, float* out, size_t cap);
/* the same with each lamp's car (its id, and x y z of its body); ids and bodies may be null */
size_t oo_traffic_lamps_of(OoTraffic* t, double cx, double cy, double radius, float* out, uint64_t* ids, float* bodies, size_t cap);
size_t oo_bus_lamps(OoBus* bus, float* out, size_t cap);
/* [smoothskin] train mesh i as its bones hold it now: 6 floats a vertex (pos, normal), mesh frame, file order */
size_t oo_bus_skinned(OoBus* bus, int32_t i, float* out, size_t cap);
/* lit [light_enh]/[light_enh_2] coronas of the bus (glows only), 10 floats each as oo_traffic_lamps */
size_t oo_bus_coronas(OoBus* bus, float* out, size_t cap);
/* lit [interiorlight]s of the bus and its sections, 8 floats each: x y z, range, r g b (0..1), level */
size_t oo_bus_interior_lights(OoBus* bus, float* out, size_t cap);
/* every AI car / towed section: x y half_length half_width (4 floats each) */
size_t oo_traffic_bodies(OoTraffic* t, float* out, size_t cap);
/* the same as boxes that are turned: middle x y, z, forward x y, half length, half width, speed (8 floats each) */
size_t oo_traffic_boxes(OoTraffic* t, float* out, size_t cap);
// The cars near the bus with their speed and weight, and its hits handed to them. While neither's step runs.
void oo_meet_traffic(OoBus* bus, OoTraffic* t, int32_t on);
/* the phase the editor shows for light `light` of crossing `object_id`: the traffic obeys it */
int32_t oo_traffic_light_set(OoTraffic* t, int64_t object_id, int32_t light, int32_t state);
/* a timetable bus on its trip: entries = (owner id, path index) pairs of the trip's track, stops = (x, y, object id,
   departure s of day) quadruples; bus_path "" = one of the map's AI buses. Returns the car id, 0 when none placed,
   UINT64_MAX while its vehicle is being read on a thread of its own (ask again before the next tick). */
uint64_t oo_traffic_service_bus(OoTraffic* t, const char* bus_path, const int64_t* entries, size_t n_entries,
                                const double* stops, size_t n_stops, const char* line, const char* terminus);
/* the same for a trip without a track (stations only): starts at the lane nearest (sx, sy), shortest way between stations */
size_t oo_traffic_car_debug(OoTraffic* t, uint64_t id, char* buf, size_t cap);
uint64_t oo_traffic_service_bus_stations(OoTraffic* t, const char* bus_path, double sx, double sy, const double* stops,
                                         size_t n_stops, const char* line, const char* terminus);
/* timetable bus `id`: its whole trip (ids, seconds of the day and names, one a line, of its n stations), after it was
   placed or given its next one; `open`: stations are still to come, handed over by _more as (x, y, object id, departure) */
int32_t oo_traffic_bus_trip(OoTraffic* t, uint64_t id, const int64_t* ids, const double* times, const char* names, size_t n,
                            const char* line, const char* terminus, int32_t open);
int32_t oo_traffic_bus_more(OoTraffic* t, uint64_t id, const double* stops, size_t n, int32_t open);
/* the next trip of its tour, once the last one is done (phase 4): 1 when it takes it on; _trip after it */
int32_t oo_traffic_bus_next(OoTraffic* t, uint64_t id, const int64_t* entries, size_t n_entries, const double* stops,
                            size_t n_stops, const char* line);
/* people on their way to its doors at stop object `stop`: open for `secs` more */
void oo_traffic_bus_hold(OoTraffic* t, uint64_t id, int64_t stop, float secs);
typedef struct OoBusInfo {
    double x, y, z;
    float heading_deg;
    float delay;        /* s behind its timetable */
    int32_t phase;      /* 0 driving 1 boarding 2 waiting, doors shut 3 closing 4 trip done */
    int32_t doors_open;
    int32_t next;       /* its next (or this) station in the trip, -1 none */
    int32_t seats, standing;
    int32_t stops_left; /* on the route it has now */
} OoBusInfo;
int32_t oo_traffic_bus_info(OoTraffic* t, uint64_t id, OoBusInfo* out);
/* [scripttexture] n as RGBA from the top: when the script has let a new picture go since the last call, or (`whole`) as it
   is. Returns its bytes, 0 none */
size_t oo_traffic_car_script_texture(OoTraffic* t, int32_t i, int32_t n, int32_t whole, uint8_t* out, size_t cap,
                                     uint32_t* w, uint32_t* h);
size_t oo_bus_script_texture(OoBus* bus, int32_t n, int32_t whole, uint8_t* out, size_t cap, uint32_t* w, uint32_t* h);
/* what car `id` does now (one call per car every half second for the editor's car window) */
typedef struct OoCarState {
    int32_t action; /* 0 driving 1 accelerating 2 braking 3 queue 4 red light 5 giving way 6 at a stop 7 pulling out /
                       parking 8 end of its way 9 waiting for room on its exit 10 held by something else (see why) 11 making way for an emergency vehicle
                       12 parked at the kerb 13 double-parked 14 emergency vehicle on duty 15 looking for a place to park */
    float speed_kmh;
    float stopped_s;
    float why_dist; /* m to what holds it, -1 none */
    uint64_t waits_on;
    char why[16];
    char phase[40]; /* timetable bus: BusService phase */
} OoCarState;
int32_t oo_traffic_car_state(OoTraffic* t, uint64_t id, OoCarState* out);
int32_t oo_traffic_car_body(OoTraffic* t, int32_t i, float* out16); /* body -> world, as oo_body_matrix */
/* the camera's view: cars out of it run their scripts / animations less often (call before each tick) */
void oo_traffic_set_view(OoTraffic* t, double dx, double dy, double dz, float fov_deg, float aspect);
/* one line on why car `id` drives where it does: lane, exits, plan, route, holds (the editor logs it on a click) */
size_t oo_traffic_car_explain(OoTraffic* t, uint64_t id, char* buf, size_t cap);
/* platform side of [busstop] object `id` (its 6th string: 0 right, 1 the other, 2 both), before placing buses */
void oo_traffic_stop_side(OoTraffic* t, int64_t id, float side);
/* how the traffic behaves: % of the cars that look for a place to park, % that double-park, mood (0 calm .. 50 as
   usual .. 100 in a hurry), emergency vehicles sent out an hour */
void oo_traffic_set_behaviour(OoTraffic* t, float park_pct, float double_pct, float mood_pct, float emergencies_per_hour);
/* a [carpark_p] space: middle on the road, heading (deg) of the car on it, whether a still car stands there, that car's
   file and paint scheme (UTF-8, may be null) */
typedef struct OoParkingSpace {
    int64_t id;
    double x, y, z;
    float heading_deg;
    int32_t taken;
    const char* car;
    const char* scheme;
} OoParkingSpace;
/* every parking space around the view as it is now (those missing are gone), and n_keep places (x y z each: bus stops)
   near which nobody double-parks */
void oo_traffic_set_parking(OoTraffic* t, const OoParkingSpace* spaces, size_t n, const double* keep_free, size_t n_keep);
/* spaces whose still car drives as a car of the traffic since the last call: (space id, car id) pairs, at most cap pairs */
size_t oo_traffic_parking_left(OoTraffic* t, int64_t* out, size_t cap);
/* 0 parked at the kerb 1 double-parked 2 parking or on the way to a space 3 emergency vehicles on duty 4 kinds of them to
   send out (-1 still looking) 5 parking spaces known 6 of them free; returns how many were written */
size_t oo_traffic_life(OoTraffic* t, int32_t* out, size_t cap);
/* motorbikes and bicycles: how many of the cars around are to be such (%); 0 only those of the map's own lists */
void oo_traffic_set_two_wheels(OoTraffic* t, float moto_pct, float bike_pct);
/* the bike lane beside path `path` of spline `owner`: its edges from the lane's middle, + right (x1 <= x0: none) */
void oo_traffic_bike_strip(OoTraffic* t, int64_t owner, int32_t path, int32_t reversed, float x0, float x1);
/* vehicle `id`: 0 no rider 1 motorbike 2 scooter 3 bicycle; rush 0 at ease .. 1 in a hurry (may be null) */
int32_t oo_traffic_car_rider(OoTraffic* t, uint64_t id, float* rush);
/* the editor's own models (UTF-8 folder) into the game's Vehicles/Feditor_DosRuedas: files written, -1 failed */
int32_t oo_two_wheels_install(const char* from);
/* The editor's own cars (assets/own_cars, no brands; in the game Vehicles/Feditor_Coches; ffi own_cars.rs) */
#define OO_OWN_CARS_API 1
typedef struct OoOwnCar {
  char file[32]; /* "hatch_a.ovh" */
  char kind[16]; /* hatch sedan familiar suv pickup furgoneta taxi deportivo clasico */
  char es[64], en[64]; /* its name (UTF-8) */
  float size[3]; /* width length height (m) */
  float mass_kg, power_kw, top_kmh;
  int32_t price, rent_day;
  int32_t seats, doors;
  int32_t tris[4]; /* triangles of each level of detail, all seats taken */
} OoOwnCar;
int32_t oo_own_cars_install(const char* from); /* files written, -1 failed */
int32_t oo_own_cars_count(void);
int32_t oo_own_cars_info(int32_t i, OoOwnCar* out); /* 1, 0 no such car */
/* what the traffic's cars are: 0 the map's 1 half of them our own 2 all of them (lorries and buses stay the map's)
   3 as 2, their files not in the game yet: nobody new on the road until they are */
void oo_traffic_set_own_cars(OoTraffic* t, int32_t mode);
/* the open doors, 8 floats each: x y z0 z1, the way along it x y, half length, half width; how many */
size_t oo_traffic_doors(OoTraffic* t, float* out, size_t cap);
/* the player's car, when it is one of ours. door 0 front left 1 front right 2 rear left 3 rear right;
   ask 0 shut 1 ajar 2 open: 1 done, -1 not ours or no such door */
int32_t oo_own_door(OoBus* bus, int32_t door, int32_t ask);
float oo_own_door_open(OoBus* bus, int32_t door); /* 0..1, -1 not ours */
/* seat 0 driver 1 beside 2 rear left 3 rear right: hip x y z in the car's frame, facing and lean (deg); its door, -1 none */
int32_t oo_own_seat(OoBus* bus, int32_t seat, float* out5);
void oo_own_sit(OoBus* bus, int32_t seat, int32_t who); /* 0 nobody, 1 or 2 a figure */
/* the next of what a service vehicle carries: 0 off 1 light bar 2 siren too (a taxi: 0 free 1 not); -1 it carries nothing */
int32_t oo_own_lamps(OoBus* bus);
/* The player's car (any car or van of the traffic; not buses, lorries or two wheels): its box, aids and works (ffi
   car_driver.rs, openOMSI rigid/car.rs) */
typedef struct OoCarSetup {
  int32_t shifting;   /* 0 by itself 1 by hand 2 by hand with the clutch */
  int32_t gears;      /* 0 the car's own, else 3..9 */
  float long_drive;   /* final drive: 1 the car's own, more = longer gears */
  int32_t aids;       /* ABS, traction and stability control where the car has them */
  int32_t easy_steer; /* keys and pads: no further than the front tyres hold */
} OoCarSetup;
typedef struct OoCarWorks {
  int32_t gear, gears, shifting;      /* -1 reverse 0 neutral */
  int32_t has, at_work;               /* bits: 1 ABS 2 traction control 4 stability control */
  int32_t stalled;
  float rpm, rpm_limit;
  float disc_c, tread_c, brakes;      /* hottest disc and tread (deg C); what is left of the brakes 0..1 */
  float slip, side_g;                 /* the worst tyre against its peak (1); sideways pull (g) */
  float best_c, boost;                /* the tread's best temperature; the turbo's pressure 0..1 */
  float tyre_c[4], core_c[4], bar[4]; /* front left, front right, rear left, rear right: tread, carcass (deg C), pressure */
  float wear[4], flat_mm[4];          /* tread gone 0..1, depth of the flat spot */
  float bent_deg, health, draft;      /* worst wheel bent by a crash, the engine's strength left, air missing behind another */
} OoCarWorks;
typedef struct OoCarTech {
  int32_t drive;                      /* 0 front 1 rear 2 all four */
  int32_t gearbox, gears;             /* 0 manual 1 automatic 2 two clutches */
  int32_t has;                        /* as OoCarWorks */
  float torque, rpm_limit;
} OoCarTech;
void oo_car_setup(const OoCarSetup* s);
int32_t oo_car_state(OoBus* bus, OoCarWorks* out); /* 1, 0 no such works; out may be null */
void oo_car_new_tyres(OoBus* bus);
int32_t oo_own_cars_tech(int32_t i, OoCarTech* out); /* 1, 0 no such car */
/* why the last timetable bus was not placed ("" when it was) */
size_t oo_traffic_last_error(OoTraffic* t, char* buf, size_t cap);
/* The traffic's sounds (ffi traffic_audio.rs), any thread. Every frame: the road (0 dry .. 1 wet .. 2 under snow),
   how far the camera is inside the player's bus (0..1) and how open that is (Snd_OutsideVol). */
void oo_traffic_sound_place(float street_cond, float cabin, float open);
/* When it changes, what stands round the camera: walls = 7 floats a building (centre x y, half width, half length,
   heading in degrees, bottom z, top z), rough = 4 floats a piece of cobbled street (x, y, radius, roughness 0..1) */
void oo_traffic_sound_map(const float* walls, size_t n_walls, const float* rough, size_t n_rough);
size_t oo_mesh_file(OoBus* bus, int32_t i, char* buf, size_t cap); /* UTF-8 .o3d path */
/* [CTC] paint of the player's train mesh i (its first repaint, as OMSI's dialog picks): "<default>	<file>
" lines */
size_t oo_bus_paint(OoBus* bus, int32_t i, char* buf, size_t cap);
/* the text a [texttexture] field (script string var or built-in string number) shows now, UTF-8 */
size_t oo_bus_texttex_string(OoBus* bus, const char* field, char* buf, size_t cap);
int32_t oo_mesh_world(OoBus* bus, int32_t i, float* out16);       /* DirectXMath row-vector, row-major */
/* the same, and in lo3 what the floats of its place leave out (m) */
int32_t oo_mesh_world_exact(OoBus* bus, int32_t i, float* out16, float* lo3);
int32_t oo_mesh_visible(OoBus* bus, int32_t i);
/* analog controls over the keys: throttle/brake 0..1, steering -1 left .. +1 right; active 0 = keys */
void oo_set_analog(OoBus* bus, int32_t active, float throttle, float brake, float steering);
float oo_inv_min_turn_radius(OoBus* bus);

/* Wheels, pedals, joysticks, gamepads and force feedback (ffi controllers.rs: openOMSI's omsi-input on a thread of its
   own). Start and stop from any thread, the rest on the main one; none of it needs oo_init. */
typedef struct OoCtlSettings {
    int32_t enabled, ff_enabled;
    float ff_gain, ff_road, ff_engine;      /* all the forces, the road's grain, the engine's buzz; 1 = as worked out */
    float deadzone, pad_deadzone;           /* 0 .. 0.3, 0 .. 0.4 */
    float steer_gain;                       /* the wheel's turn over the bus's: past the bus's lock there is a stop */
    float pedal_throttle, pedal_brake;      /* curve of the pedals, 1 = straight */
} OoCtlSettings;
typedef struct OoCtlFrame {
    float dt;
    int32_t focused, driving, paused;
    int32_t analog;  /* the controls may go to the bus (no autopilot, no mouse driving) */
    int32_t capture; /* a button is being assigned */
} OoCtlFrame;
typedef struct OoCtlOut {
    int32_t devices, pad, used;             /* connected; sticks below are valid; the bus is a controller's now */
    float look[2];                          /* right, down */
    float left[2], right[2], triggers[2];   /* while nobody drives: right and up positive */
    float steering, throttle, brake, clutch;
    float force;                            /* simulated wheel only */
} OoCtlOut;
int32_t oo_ctl_start(const char* omsi_root, const char* own_cfg, void* window, OoLogFn log_fn);
void oo_ctl_stop(void); /* the wheel is let go before it returns */
void oo_ctl_settings(const OoCtlSettings* s);
/* every frame before oo_tick: without it for 250 ms the forces go off. bus may be null. 0 = not running */
int32_t oo_ctl_frame(OoBus* bus, const OoCtlFrame* frame, OoCtlOut* out);
/* 0 none, 1 action, 2 action again (held), 3 gamepad button by name, 4 "device<TAB>button" while assigning,
   5 device set up by itself, 6 device not set up, 7 direction test done (pressed = it worked) */
int32_t oo_ctl_event(char* buf, size_t cap, int32_t* pressed);
void oo_ctl_action(OoBus* bus, const char* action, int32_t pressed, int32_t repeat);
/* for a screen of buttons (ffi phone.rs): whether the bus does something with an action; every key its scripts answer, a
   line each; the destinations of its depot file, a line each, and the one on its signs */
int32_t oo_bus_has_key(OoBus* bus, const char* action);
size_t oo_bus_keys(OoBus* bus, char* buf, size_t cap);
size_t oo_bus_termini(OoBus* bus, char* buf, size_t cap);
int32_t oo_bus_set_terminus(OoBus* bus, int32_t i, const char* line);
int32_t oo_bus_set_date(OoBus* bus, int32_t year, int32_t month, int32_t day);
size_t oo_ctl_devices(char* buf, size_t cap); /* text, see list_text in controllers.rs; returns the length it needs */
void oo_ctl_set(const char* device, const char* what, int32_t index, const char* value);
void oo_ctl_test(const char* device);
void oo_ctl_sim(const char* line); /* simulated devices, only with FEDITOR_SIM_CONTROLS */
/* record every output device (loopback) for `seconds`: levels in the log, WAVs in wav_dir */
int32_t oo_audio_probe(float seconds, const char* wav_dir);
/* log openOMSI's report of the sound set (entries heard / off and why) */
void oo_sound_report(OoBus* bus);
void oo_debug_wheels(OoBus* bus);

/* viaje del jugador (ffi/omsi_vehicle_ffi/src/duty.rs): horario como texto, avance con la hora del mapa */
int32_t oo_duty_load(OoBus* bus, const char* text, const char* line, const char* tour, int32_t trip_index, int32_t picked, int32_t start_stop); /* start_stop: -1 sin parada elegida; >= 0 sigue desde esa parada (no se coloca el bus) */
void oo_duty_clear(OoBus* bus);
int32_t oo_duty_update(OoBus* bus, double day_time);
int32_t oo_duty_active(OoBus* bus);
uint64_t oo_duty_run(OoBus* bus);
int32_t oo_duty_trip_index(OoBus* bus);
int32_t oo_duty_next_stop(OoBus* bus);
int32_t oo_duty_at_stop(OoBus* bus);
int32_t oo_duty_done(OoBus* bus);
double oo_duty_delay(OoBus* bus, double day_time);
int32_t oo_duty_learn_places(OoBus* bus, const char* text);

/* the people at the stops and in the buses (ffi/omsi_vehicle_ffi/src/people.rs, openOMSI's PeopleSim). Only
   oo_people_step may run off the main thread, and nothing else of the traffic or of oo_people_before meanwhile */
typedef struct OoPeople OoPeople;
typedef struct OoPeopleStop {
    int64_t id;
    double x, y, z, heading;
    float enter_max, enter_min, exit_weight, side, length;
    const char* name;
} OoPeopleStop;
typedef struct OoPeopleObject {
    int64_t id;
    double x, y, z, heading;
    const char* sco;
} OoPeopleObject;
typedef struct OoPerson {
    uint32_t id;
    int32_t look;    /* figure and clothes */
    int32_t pose;
    int32_t skin;    /* a skin of their own in this picture (oo_people_skin), -1 none */
    uint64_t bus;    /* the traffic's vehicle they ride in, 0 none, UINT64_MAX the player's bus */
    float lo[3];     /* what the floats of the place leave out (m) */
    float interior;
    float m[16];     /* DirectXMath row-vector, row-major */
    int32_t prop;    /* 1 a wheelchair, 2 a pram, 3 a baby in the arms, 4 a white cane, 5 an open umbrella; + 16 a dog's lead in the right hand */
    int32_t moves;   /* their own skin is not that of the frame before */
    float rolled;    /* how far their wheelchair has gone (m, round and round up to 1000) */
    float spare;
} OoPerson;
/* what happened to somebody. kind: 1 asks the driver `what` (1 goes to `text`?, 2 may I get off at the front?, 3 ramp in,
   4 ramp out, 5 which line?, 6 push my wheelchair?), 2 fell (what 1: off the seat), 3 complains, 4 run over (value km/h),
   5 thanks (what 9: for being let across the street), 6 the question is over, 7 was given a seat, 8 angry, 9 says `what` (1 I am fine
   again, 2 are you all right?, 3 all right, all right!, 4 good day, 5 help me, 6 was run down by the traffic, 7 who helps me in with the wheelchair?, 8 I do). The value of 5
   and 8: how much */
typedef struct OoFolkEvent {
    int32_t kind;
    uint32_t id;
    int32_t what;
    float value;
    char text[96];
} OoFolkEvent;
typedef struct OoPeopleView {
    double x, y, z, dx, dy, dz;
    float fov_deg, aspect;
} OoPeopleView;
typedef struct OoPeopleStats {
    int32_t people, waiting, riding_mine, riding_ai, skins, on_mine, off_mine, on_ai, off_ai, stops, places, looks, strolling;
    int32_t alighting_mine; /* in my bus, on their way to the door: they want to get off */
    float step_ms, worst_ms;
} OoPeopleStats;
OoPeople* oo_people_create(const char* map_dir, int32_t max_people, int32_t near_max, float density); /* slow: on a worker */
void oo_people_destroy(OoPeople* p);
void oo_people_set_limits(OoPeople* p, int32_t max_people, int32_t near_max, float density);
// `stops` (0..1) of the stops have about `each` people whatever the timetable says; `walking` on the pavements nearby.
void oo_people_set_crowd(OoPeople* p, float stops, float each, int32_t walking);
void oo_people_set_ground(OoPeople* p, OoGroundFn fn, void* user);
void oo_people_set_map(OoPeople* p, const OoPeopleStop* stops, size_t n_stops, const OoPeopleObject* objects, size_t n_objects);
void oo_people_before(OoPeople* p, OoBus* bus, const char* trip, int32_t next, int32_t done, float delay_s);
void oo_people_step(OoPeople* p, OoTraffic* t, float dt, double day_s, const OoPeopleView* view);
/* once a frame, dt seconds after the one before (0: paused): between the steps, so that nobody jerks */
size_t oo_people_picture(OoPeople* p, OoBus* bus, float dt, OoPerson* out, size_t cap);
/* these return how many there are, and write them when `cap` is enough */
size_t oo_people_skin(OoPeople* p, int32_t k, float* out, size_t cap);                      /* 6 a vertex */
size_t oo_people_pose_mesh(OoPeople* p, int32_t look, int32_t pose, float* out, size_t cap); /* 8 a vertex */
size_t oo_people_look_indices(OoPeople* p, int32_t look, uint32_t* out, size_t cap);
int32_t oo_people_look_material(OoPeople* p, int32_t look, int32_t k, uint32_t* first, uint32_t* count, int32_t* alpha, char* file, size_t cap);
int32_t oo_people_stats(OoPeople* p, OoPeopleStats* out);
void oo_people_leave_traffic(OoTraffic* t);
/* the customer of the player's own car. what: 1 stand at x, y, z looking `heading`, 2 get in, 3 get out, 4 come to x, y, z,
   5 go. _at: 0 nobody, 1 waits, 2 walks, 3 gets in, 4 aboard, 5 gets out, 6 gone, 7 at the point they came to */
void oo_people_fare(OoPeople* p, int32_t what, double x, double y, double z, double heading);
int32_t oo_people_fare_at(OoPeople* p);
/* mate k (0..3) of the player's refuse lorry. what: 1 walk to x, y, z and look `heading` there, 2 stand at x, y, z of the
   vehicle's own frame, 0 go; hands: 1 both before them; pace m/s. _at: 0 none, 1 there, 2 walks, 3 on the vehicle; who: their id */
#define OO_CREW_API 1
void oo_people_crew(OoPeople* p, int32_t k, int32_t what, double x, double y, double z, double heading, float pace, int32_t hands);
int32_t oo_people_crew_at(OoPeople* p, int32_t k, uint32_t* who);
/* the player's own body, one of the map's people, in the picture of this very frame: call it before oo_people_picture, every
   frame. on: 0 none, 1 whole, 2 without the head (the camera is in it). human: 0 .. _humans - 1, -1 a grown-up, always the
   same on a map. The feet at x, y, z looking `heading` (degrees); speed m/s, below 0 backwards; sit 1: seated, and x, y, z is
   where the hip meets the seat. Its OoPerson has the id OO_BODY_ID and bus UINT64_MAX. Nobody steps aside for it: that is
   oo_people_me */
#define OO_BODY_API 1
#define OO_BODY_ID 0x7FFFFFFEu
void oo_people_body(OoPeople* p, int32_t on, int32_t human, double x, double y, double z, double heading, float speed, int32_t sit);
int32_t oo_people_humans(OoPeople* p); /* how many there are to choose from, each figure in each of its clothes */
/* while no step runs. questions: 0 none, 1 they ask the player who drives, 2 the editor drives the bus: nobody asks, and
   after a minute with its doors open at a stop nobody else gets on */
void oo_people_set_feel(OoPeople* p, float feel); /* how much of the bus's push its riders feel, 1: all of it */
void oo_people_set_folk(OoPeople* p, float share, int32_t questions);
void oo_people_set_stop_most(OoPeople* p, int32_t most); /* while no step runs: never more than so many wait at one stop (0: no limit) */
void oo_people_set_dogs(OoPeople* p, float share); /* while no step runs: which share of those who stroll has a dog */
void oo_people_set_arms(OoPeople* p, const uint64_t* ids, size_t n); /* while no step runs: whose arm is out (oo_wild_arms) */
/* while no step runs: rain 0..1 (snow 1: it snows), police on the pavements, by_town 1: the share of _set_crowd is that of an
   ordinary street at noon, more or fewer by the place, the hour and the weather */
void oo_people_set_city(OoPeople* p, float rain, int32_t snow, int32_t police, int32_t by_town);
/* 1 yes, 2 no, 3 don't know, 4 take another line; ramp: 1 down it goes, 2 there is none, 3 I come to help, 4 the others
   lift them; 10 take hold of the wheelchair or let go of it */
void oo_people_answer(OoPeople* p, uint32_t id, int32_t answer);
void oo_people_me(OoPeople* p, int32_t on, double x, double y, double z, double heading);
int32_t oo_people_event(OoPeople* p, OoFolkEvent* out);

/* ---- what else lives in the streets round the view (wild/): one thread, the editor's ---- */
typedef struct OoWild OoWild;
typedef struct OoWildView {
    float x, y, z, dt, hour;
    float rain;           /* 0..1 */
    float wind_x, wind_y; /* m/s */
    int32_t month;
    int32_t what;         /* the sum of 1 birds, 2 dogs, 4 rats, 8 litter, 16 leaves */
    int32_t most_birds, most_leaves, most_litter; /* at a time; the leaves in the air */
    float leaves, litter; /* how much lies on the ground, 1 as usual */
} OoWildView;
typedef struct OoWildMover {
    uint64_t id;
    float x, y, z, heading;  /* degrees */
    float wide, lon, speed;  /* half across, half along (m), m/s */
    int32_t kind;            /* 0 somebody on foot, 1 a vehicle, 2 somebody with a dog (where they are in this picture) */
} OoWildMover;
/* kind: 0 a pavement, 1 a square or a park, 2 water, 3 something high to sit on, 4 the roof of a parked car, 5 a bin,
   6 a tree that sheds its leaves, 7 a bus stop, 8 the edge of a pavement */
typedef struct OoWildPlace {
    int64_t id;
    int32_t kind;
    float x, y, z, heading; /* of a tree: how wide its crown is */
    float size;             /* ... and how high it is */
} OoWildPlace;
typedef struct OoWildThing {
    int32_t mesh;
    float m[16]; /* row-vector, row-major */
} OoWildThing;
typedef struct OoWildPart {
    uint32_t first, count;
    float rgba[4];
    int32_t holes; /* 1: the picture (assets/wild/wild.png) is seen through in places */
} OoWildPart;
typedef int32_t (*OoWildGroundFn)(void* user, float x, float y, float z, float* out_z);
OoWild* oo_wild_create(void);
void oo_wild_destroy(OoWild* w);
void oo_wild_places(OoWild* w, const OoWildPlace* p, size_t n); /* all of them near the view, each time */
size_t oo_wild_frame(OoWild* w, const OoWildView* view, const OoWildMover* movers, size_t n, OoWildGroundFn ground, void* user, OoWildThing* out, size_t cap);
size_t oo_wild_arms(OoWild* w, uint64_t* out, size_t cap); /* who lets go of something just now: for oo_people_set_arms */
/* mesh k, 8 floats a vertex; sizes: vertices, indices, parts, written when `caps` are enough. 0: there is none */
int32_t oo_wild_mesh(int32_t k, float* v, uint32_t* i, OoWildPart* parts, const size_t* caps, size_t* sizes);

/* Animations out of files (.glb .gltf .fbx .bvh) for the people, whatever people there are. What they do: 0 walk 1 run 2 stand
   3 sit 4 talk 5 phone 6 wave 7 change a wheel 8 carry 9 wheelchair. Any thread. */
int32_t oo_clips_read(const char* path, char* out, size_t cap); /* a line each: "what|seconds|name"; 0: none, `out` says why */
int32_t oo_clips_set(int32_t act, const char* path, const char* name); /* no path: as the game has it */
void oo_clips_on(int32_t on);

#ifdef __cplusplus
}
#endif
