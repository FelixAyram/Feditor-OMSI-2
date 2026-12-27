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
/* the ground at (x, y): the highest face at or under top (returns 1) and the lowest one over it (2; both: 3), called from
   the physics thread; null takes it back (thread ended first) */
typedef int32_t (*OoSharedGroundFn)(void* user, double x, double y, double top, double* out_below, double* out_above);
void oo_set_shared_ground(OoBus* bus, OoSharedGroundFn fn, void* user);
void oo_ground_changed(OoBus* bus);
void oo_set_physics_thread(OoBus* bus, int32_t on);
void oo_physics_hold(OoBus* bus, int32_t on);
float oo_physics_cost(OoBus* bus); /* us a step on its thread, 0 = stepped with the picture */

void oo_key(OoBus* bus, const char* action, int32_t pressed);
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
int32_t oo_var_slot(OoBus* bus, const char* name);
float oo_var_at(OoBus* bus, int32_t slot);
float oo_var(OoBus* bus, const char* name, float fallback);
int32_t oo_set_var(OoBus* bus, const char* name, float value);
/* repaints: how many, the name of k (k < 0: the one on), put the one named on (-1: none of that name) */
int32_t oo_paint_count(OoBus* bus);
size_t oo_paint_name(OoBus* bus, int32_t k, char* buf, size_t cap);
int32_t oo_set_paint(OoBus* bus, const char* name);
/* the weather its scripts read: PrecipType 0/1/2, PrecipRate 0..1, StreetCond 0 dry .. 1 wet .. 2 snow */
int32_t oo_set_weather(OoBus* bus, float precip_type, float precip_rate, float street_cond);
int32_t oo_status(OoBus* bus, OoStatus* out);
/* meshes as openOMSI poses them (LOD 0, model.cfg order) */
int32_t oo_mesh_count(OoBus* bus); /* the front section's meshes, then each coupled section's */
int32_t oo_section_count(OoBus* bus);  /* sections coupled behind the bus (articulated, trailers) */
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
/* record every output device (loopback) for `seconds`: levels in the log, WAVs in wav_dir */
int32_t oo_audio_probe(float seconds, const char* wav_dir);
/* log openOMSI's report of the sound set (entries heard / off and why) */
void oo_sound_report(OoBus* bus);
void oo_debug_wheels(OoBus* bus);

#ifdef __cplusplus
}
#endif
