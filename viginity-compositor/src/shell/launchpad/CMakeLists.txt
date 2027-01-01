add_library(viginity-shell-launchpad STATIC
    launchpad.cpp
    launchpad.h
    launchpad_model.cpp
    launchpad_model.h
)
target_link_libraries(viginity-shell-launchpad PUBLIC viginity-shell-dock)
