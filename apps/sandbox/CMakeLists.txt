add_executable(sandbox main.cpp)
target_link_libraries(sandbox PRIVATE obskur)
obskur_set_warnings(sandbox)
