# demo_m6 (roadmap M6.4): shadows and grounding on the multi-level terrain of demo_m2 and demo_m3:
# blob and silhouette shadows under the hero, standing stones with occluders, ray-marched sun
# shadows that sweep with a fast day, and a lamp whose light casts shadows at night.
# --autopilot walks off the plateau and through the day and checks the shadow pass.
add_executable(demo_m6 main.cpp)
target_link_libraries(demo_m6 PRIVATE obskur obskur_devart_lib)
obskur_set_warnings(demo_m6)
