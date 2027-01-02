// Stand-ins for the openOMSI vehicle DLL when it is not built (no cargo): oo_init reports failure, so
// the editor bus uses the C++ vehicle runtime and never calls the rest.
#include "omsi/vehicle/oo_vehicle.h"

extern "C" {
int32_t oo_init(const char*, OoLogFn) { return 0; }
OoBus* oo_spawn(const char*, double, double, double, double) { return nullptr; }
void oo_despawn(OoBus*) {}
void oo_set_ground(OoBus*, OoGroundFn, void*) {}
void oo_set_wear(OoBus*, float, float, float, int32_t) {}
void oo_set_obstacles(OoBus*, const OoBox*, size_t) {}
void oo_set_wheel_walls(OoBus*, int32_t) {}
int32_t oo_set_precise_collision(OoBus*, int32_t) { return 0; }
size_t oo_precise_lines(OoBus*, float*, size_t) { return 0; }
void oo_set_crash_damage(OoBus*, int32_t) {}
int32_t oo_repair(OoBus*) { return 0; }
void oo_meet_traffic(OoBus*, OoTraffic*, int32_t) {}
int32_t oo_volume_wheels(OoBus*, int32_t) { return 0; }
int32_t oo_wheel_strips(OoBus*, int32_t) { return 0; }
int32_t oo_wheel_count(OoBus*) { return 0; }
int32_t oo_wheel_setup_get(OoBus*, int32_t, OoWheelSetup*) { return 0; }
int32_t oo_wheel_setup_set(OoBus*, int32_t, const OoWheelSetup*) { return 0; }
int32_t oo_wheel_state(OoBus*, int32_t, OoWheelState*) { return 0; }
size_t oo_wheel_dots(OoBus*, int32_t, float*, size_t) { return 0; }
int32_t oo_wheel_flank(OoBus*, int32_t, float*) { return 0; }
int32_t oo_wheel_bend(OoBus*, int32_t, float, float*, size_t) { return 0; }
void oo_tyre_sound(OoBus*, int32_t, float, float, float) {}
void oo_tyre_surface(OoBus*, int32_t, int32_t, float, float) {}
int32_t oo_tyre_state(OoBus*, int32_t, float*, int32_t*) { return 0; }
void oo_set_shared_ground(OoBus*, OoSharedGroundFn, void*) {}
void oo_ground_changed(OoBus*) {}
void oo_set_physics_thread(OoBus*, int32_t) {}
void oo_physics_hold(OoBus*, int32_t) {}
float oo_physics_cost(OoBus*) { return 0.f; }
void oo_key(OoBus*, const char*, int32_t) {}
size_t oo_control_name(const char*, const char*, char*, size_t) { return 0; }
void oo_autostart(OoBus*) {}
void oo_set_water(OoBus*, const float*, int32_t) {}
int32_t oo_section_wheels(OoBus*, float*, int32_t) { return 0; }
size_t oo_water_flow(OoWater*, float*, size_t) { return 0; }
OoWater* oo_water_create(int32_t, float) { return nullptr; }
void oo_water_destroy(OoWater*) {}
int32_t oo_water_size(OoWater*) { return 0; }
void oo_water_place(OoWater*, int64_t, int64_t, int32_t) {}
void oo_water_forget(OoWater*, float, float, float, float) {}
size_t oo_water_missing(OoWater*, int32_t*, size_t) { return 0; }
void oo_water_ground(OoWater*, const int32_t*, const float*, const uint8_t*, size_t) {}
void oo_water_wheels(OoWater*, const OoWaterWheel*, size_t) {}
void oo_water_step(OoWater*, float, float) {}
size_t oo_water_picture(OoWater*, float*, size_t, uint16_t*, size_t, float*, double*) { return 0; }
void oo_tick(OoBus*, float, float, float, float, float, float, float) {}
int32_t oo_duty_load(OoBus*, const char*, const char*, const char*, int32_t, int32_t, int32_t) { return -1; }
void oo_duty_clear(OoBus*) {}
int32_t oo_duty_update(OoBus*, double) { return -1; }
int32_t oo_duty_active(OoBus*) { return 0; }
uint64_t oo_duty_run(OoBus*) { return 0; }
int32_t oo_duty_trip_index(OoBus*) { return -1; }
int32_t oo_duty_next_stop(OoBus*) { return -1; }
int32_t oo_duty_at_stop(OoBus*) { return 0; }
int32_t oo_duty_done(OoBus*) { return 0; }
double oo_duty_delay(OoBus*, double) { return 0.0; }
int32_t oo_duty_learn_places(OoBus*, const char*) { return -1; }
OoPeople* oo_people_create(const char*, int32_t, int32_t, float) { return nullptr; }
void oo_people_destroy(OoPeople*) {}
void oo_people_set_limits(OoPeople*, int32_t, int32_t, float) {}
void oo_people_set_crowd(OoPeople*, float, float, int32_t) {}
void oo_people_set_city(OoPeople*, float, int32_t, int32_t, int32_t) {}
void oo_people_set_ground(OoPeople*, OoGroundFn, void*) {}
void oo_people_set_map(OoPeople*, const OoPeopleStop*, size_t, const OoPeopleObject*, size_t) {}
void oo_people_before(OoPeople*, OoBus*, const char*, int32_t, int32_t, float) {}
void oo_people_step(OoPeople*, OoTraffic*, float, double, const OoPeopleView*) {}
size_t oo_people_picture(OoPeople*, OoBus*, float, OoPerson*, size_t) { return 0; }
size_t oo_people_skin(OoPeople*, int32_t, float*, size_t) { return 0; }
size_t oo_people_pose_mesh(OoPeople*, int32_t, int32_t, float*, size_t) { return 0; }
size_t oo_people_look_indices(OoPeople*, int32_t, uint32_t*, size_t) { return 0; }
int32_t oo_people_look_material(OoPeople*, int32_t, int32_t, uint32_t*, uint32_t*, int32_t*, char*, size_t) { return 0; }
int32_t oo_people_stats(OoPeople*, OoPeopleStats*) { return 0; }
void oo_people_leave_traffic(OoTraffic*) {}
void oo_people_set_folk(OoPeople*, float, int32_t) {}
void oo_people_fare(OoPeople*, int32_t, double, double, double, double) {}
int32_t oo_people_fare_at(OoPeople*) { return 0; }
void oo_people_answer(OoPeople*, uint32_t, int32_t) {}
void oo_people_me(OoPeople*, int32_t, double, double, double, double) {}
int32_t oo_people_event(OoPeople*, OoFolkEvent*) { return 0; }
void oo_people_crew(OoPeople*, int32_t, int32_t, double, double, double, double, float, int32_t) {}
int32_t oo_people_crew_at(OoPeople*, int32_t, uint32_t*) { return 0; }
void oo_people_body(OoPeople*, int32_t, int32_t, double, double, double, double, float, int32_t) {}
int32_t oo_people_humans(OoPeople*) { return 0; }
int32_t oo_body_matrix(OoBus*, float*) { return 0; }
int32_t oo_pose(OoBus*, double*) { return 0; }
int32_t oo_var_slot(OoBus*, const char*) { return -1; }
float oo_var_at(OoBus*, int32_t) { return 0.f; }
float oo_var(OoBus*, const char*, float fallback) { return fallback; }
int32_t oo_set_var(OoBus*, const char*, float) { return 0; }
int32_t oo_set_weather(OoBus*, float, float, float) { return 0; }
int32_t oo_set_time(OoBus*, double) { return 0; }
void oo_set_ambient(float, float) {}
int32_t oo_set_air(OoBus*, float, float, float, float) { return 0; }
int32_t oo_cabin_air(OoBus*, float, int32_t, float*) { return 0; }
int32_t oo_paint_count(OoBus*) { return 0; }
size_t oo_paint_name(OoBus*, int32_t, char*, size_t) { return 0; }
int32_t oo_set_paint(OoBus*, const char*) { return -1; }
int32_t oo_status(OoBus*, OoStatus*) { return 0; }
int32_t oo_mesh_count(OoBus*) { return 0; }
int32_t oo_section_count(OoBus*) { return 0; }
int32_t oo_section_body(OoBus*, int32_t, float*, float*) { return 0; }
int32_t oo_section_info(OoBus*, int32_t, char*, size_t, int32_t*, int32_t*) { return 0; }
OoTraffic* oo_traffic_create(const char*, int32_t, float, int32_t) { return nullptr; }
void oo_traffic_destroy(OoTraffic*) {}
void oo_traffic_set_target(OoTraffic*, int32_t, float) {}
void oo_traffic_set_ground(OoTraffic*, OoGroundFn, void*) {}
int32_t oo_traffic_light_program(OoTraffic*, int64_t, const char*) { return -1; }
int32_t oo_traffic_add_lanes(OoTraffic*, const OoLaneDesc*, size_t, const float*, const float*) { return 0; }
int32_t oo_traffic_retire_owner(OoTraffic*, int64_t, int32_t) { return 0; }
void oo_traffic_tick(OoTraffic*, float, double, double, double, double, double, const double*, float) {}
int32_t oo_traffic_lane_count(OoTraffic*) { return 0; }
int32_t oo_traffic_car_count(OoTraffic*) { return 0; }
int32_t oo_traffic_car(OoTraffic*, int32_t, uint64_t*, int32_t*) { return 0; }
size_t oo_traffic_car_part_file(OoTraffic*, int32_t, int32_t, char*, size_t) { return 0; }
int32_t oo_traffic_car_mesh_part(OoTraffic*, int32_t, int32_t) { return -1; }
int32_t oo_traffic_car_tail(OoTraffic*, int32_t, float*, int32_t) { return 0; }
size_t oo_traffic_car_mesh_file(OoTraffic*, int32_t, int32_t, char*, size_t) { return 0; }
int32_t oo_traffic_car_mesh_world(OoTraffic*, int32_t, int32_t, float*) { return 0; }
size_t oo_traffic_car_paint(OoTraffic*, int32_t, int32_t, char*, size_t) { return 0; }
size_t oo_traffic_stats(OoTraffic*, char*, size_t) { return 0; }
void oo_traffic_set_bus(OoTraffic*, OoBus*) {}
float oo_traffic_car_var(OoTraffic*, int32_t, const char*, float f) { return f; }
void oo_traffic_set_night(OoTraffic*, int32_t) {}
int32_t oo_bus_set_depot(OoBus*, const char*, const char*, const char*) { return 0; }
int32_t oo_find_depot(const char*, const char*) { return 0; }
size_t oo_traffic_car_texttex_string(OoTraffic*, int32_t, const char*, char*, size_t) { return 0; }
int32_t oo_traffic_remove_car(OoTraffic*, uint64_t) { return 0; }
int32_t oo_teleport(OoBus*, double, double, double, double) { return 0; }
int32_t oo_is_rail(OoBus*) { return 0; }
int32_t oo_rail_tracks(OoBus*, const int64_t*, size_t, const float*) { return 0; }
size_t oo_traffic_lamps(OoTraffic*, double, double, double, float*, size_t) { return 0; }
size_t oo_traffic_lamps_of(OoTraffic*, double, double, double, float*, uint64_t*, float*, size_t) { return 0; }
size_t oo_bus_lamps(OoBus*, float*, size_t) { return 0; }
size_t oo_traffic_bodies(OoTraffic*, float*, size_t) { return 0; }
size_t oo_traffic_boxes(OoTraffic*, float*, size_t) { return 0; }
int32_t oo_traffic_light_set(OoTraffic*, int64_t, int32_t, int32_t) { return 0; }
uint64_t oo_traffic_service_bus(OoTraffic*, const char*, const int64_t*, size_t, const double*, size_t, const char*,
                                const char*) { return 0; }
size_t oo_traffic_car_debug(OoTraffic*, uint64_t, char*, size_t) { return 0; }
int32_t oo_traffic_car_state(OoTraffic*, uint64_t, OoCarState*) { return 0; }
int32_t oo_traffic_bus_trip(OoTraffic*, uint64_t, const int64_t*, const double*, const char*, size_t, const char*, const char*,
                            int32_t) { return 0; }
int32_t oo_traffic_bus_more(OoTraffic*, uint64_t, const double*, size_t, int32_t) { return 0; }
int32_t oo_traffic_bus_next(OoTraffic*, uint64_t, const int64_t*, size_t, const double*, size_t, const char*) { return 0; }
void oo_traffic_bus_hold(OoTraffic*, uint64_t, int64_t, float) {}
int32_t oo_traffic_bus_info(OoTraffic*, uint64_t, OoBusInfo*) { return 0; }
size_t oo_traffic_car_script_texture(OoTraffic*, int32_t, int32_t, int32_t, uint8_t*, size_t, uint32_t*, uint32_t*) { return 0; }
size_t oo_bus_script_texture(OoBus*, int32_t, int32_t, uint8_t*, size_t, uint32_t*, uint32_t*) { return 0; }
int32_t oo_traffic_car_body(OoTraffic*, int32_t, float*) { return 0; }
void oo_traffic_set_view(OoTraffic*, double, double, double, float, float) {}
size_t oo_traffic_car_explain(OoTraffic*, uint64_t, char*, size_t) { return 0; }
void oo_traffic_set_screen(OoTraffic*, float) {}
int32_t oo_traffic_car_parts(OoTraffic*, int32_t, float*, int32_t) { return 0; }
int32_t oo_traffic_car_mesh_local(OoTraffic*, int32_t, int32_t, float*) { return 0; }
int32_t oo_traffic_meshes_due(OoTraffic*, uint64_t, uint32_t, float, float, uint32_t, int32_t, int32_t) { return 0; }
int32_t oo_traffic_car_driver(OoTraffic*, uint64_t, float*) { return 0; }
int32_t oo_traffic_car_errand(OoTraffic*, uint64_t, int32_t*) { return 0; }
void oo_traffic_set_rain(OoTraffic*, float) {}
void oo_traffic_set_manners(OoTraffic*, int32_t) {}
void oo_traffic_set_deep(OoTraffic*, const float*, size_t) {}
void oo_traffic_set_flats(OoTraffic*, float) {}
uint64_t oo_traffic_tow_call(OoTraffic*, double, double, double, double, double*) { return 0; }
void oo_traffic_tow_hook(OoTraffic*, int32_t, double, double, double) {}
int32_t oo_traffic_tow_start(OoTraffic*, uint64_t) { return 0; }
void oo_traffic_tow_end(OoTraffic*, uint64_t, int32_t) {}
int32_t oo_traffic_tow_state(OoTraffic*, uint64_t, double*) { return 0; }
OoSmooth* oo_smooth_create(void) { return nullptr; }
void oo_smooth_destroy(OoSmooth*) {}
void oo_smooth_clear(OoSmooth*) {}
void oo_smooth_arrived(OoSmooth*, double, double) {}
void oo_smooth_push(OoSmooth*, double, uint64_t, const float*, int32_t) {}
double oo_smooth_step(OoSmooth*, double now, double) { return now; }
int32_t oo_smooth_pose(OoSmooth*, uint64_t, float*, int32_t) { return 0; }
void oo_smooth_forget(OoSmooth*, uint64_t) {}
void oo_smooth_mesh(const float*, const float*, float, float*) {}
void oo_traffic_stop_side(OoTraffic*, int64_t, float) {}
void oo_traffic_set_behaviour(OoTraffic*, float, float, float, float) {}
void oo_traffic_set_parking(OoTraffic*, const OoParkingSpace*, size_t, const double*, size_t) {}
size_t oo_traffic_parking_left(OoTraffic*, int64_t*, size_t) { return 0; }
size_t oo_traffic_life(OoTraffic*, int32_t*, size_t) { return 0; }
void oo_traffic_set_two_wheels(OoTraffic*, float, float) {}
void oo_traffic_bike_strip(OoTraffic*, int64_t, int32_t, int32_t, float, float) {}
int32_t oo_traffic_car_rider(OoTraffic*, uint64_t, float*) { return 0; }
int32_t oo_two_wheels_install(const char*) { return -1; }
int32_t oo_own_cars_install(const char*) { return -1; }
int32_t oo_own_cars_count(void) { return 0; }
int32_t oo_own_cars_info(int32_t, OoOwnCar*) { return 0; }
void oo_traffic_set_own_cars(OoTraffic*, int32_t) {}
size_t oo_traffic_doors(OoTraffic*, float*, size_t) { return 0; }
int32_t oo_own_door(OoBus*, int32_t, int32_t) { return -1; }
float oo_own_door_open(OoBus*, int32_t) { return -1.f; }
int32_t oo_own_seat(OoBus*, int32_t, float*) { return -1; }
void oo_own_sit(OoBus*, int32_t, int32_t) {}
int32_t oo_own_lamps(OoBus*) { return -1; }
void oo_car_setup(const OoCarSetup*) {}
int32_t oo_car_state(OoBus*, OoCarWorks*) { return 0; }
void oo_car_new_tyres(OoBus*) {}
int32_t oo_own_cars_tech(int32_t, OoCarTech*) { return 0; }
size_t oo_traffic_last_error(OoTraffic*, char*, size_t) { return 0; }
uint64_t oo_traffic_service_bus_stations(OoTraffic*, const char*, double, double, const double*, size_t, const char*,
                                         const char*) { return 0; }
void oo_traffic_sound_place(float, float, float) {}
void oo_traffic_sound_map(const float*, size_t, const float*, size_t) {}
size_t oo_mesh_file(OoBus*, int32_t, char*, size_t) { return 0; }
size_t oo_bus_paint(OoBus*, int32_t, char*, size_t) { return 0; }
size_t oo_bus_skinned(OoBus*, int32_t, float*, size_t) { return 0; }
size_t oo_bus_coronas(OoBus*, float*, size_t) { return 0; }
size_t oo_bus_interior_lights(OoBus*, float*, size_t) { return 0; }
size_t oo_bus_texttex_string(OoBus*, const char*, char*, size_t) { return 0; }
int32_t oo_mesh_world(OoBus*, int32_t, float*) { return 0; }
int32_t oo_mesh_world_exact(OoBus*, int32_t, float*, float*) { return 0; }
int32_t oo_mesh_visible(OoBus*, int32_t) { return 1; }
void oo_set_analog(OoBus*, int32_t, float, float, float) {}
float oo_inv_min_turn_radius(OoBus*) { return 0.1f; }
int32_t oo_ctl_start(const char*, const char*, void*, OoLogFn) { return 0; }
void oo_ctl_stop(void) {}
void oo_ctl_settings(const OoCtlSettings*) {}
int32_t oo_ctl_frame(OoBus*, const OoCtlFrame*, OoCtlOut*) { return 0; }
int32_t oo_ctl_event(char*, size_t, int32_t*) { return 0; }
void oo_ctl_action(OoBus*, const char*, int32_t, int32_t) {}
size_t oo_ctl_devices(char*, size_t) { return 0; }
void oo_ctl_set(const char*, const char*, int32_t, const char*) {}
void oo_ctl_test(const char*) {}
void oo_ctl_sim(const char*) {}
int32_t oo_audio_probe(float, const char*) { return 0; }
void oo_sound_report(OoBus*) {}
void oo_debug_wheels(OoBus*) {}
void oo_set_wear(OoBus*, float, float, float, int32_t) {}
void oo_people_fare(OoPeople*, int32_t, double, double, double, double) {}
int32_t oo_people_fare_at(OoPeople*) { return 0; }
void oo_people_set_folk(OoPeople*, float, int32_t) {}
void oo_people_answer(OoPeople*, uint32_t, int32_t) {}
void oo_people_me(OoPeople*, int32_t, double, double, double, double) {}
int32_t oo_people_event(OoPeople*, OoFolkEvent*) { return 0; }
}
