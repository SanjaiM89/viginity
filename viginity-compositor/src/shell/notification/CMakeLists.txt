add_library(viginity-shell-notification STATIC
    dynamic_island_bridge.cpp
    dynamic_island_bridge.h
    notification.cpp
    notification.h
    notification_images.cpp
    notification_images.h
    notification_models.cpp
    notification_models.h
    notification_server.cpp
    notification_server.h
    notification_settings.cpp
    notification_settings.h
    notifications.cpp
    notifications.h
)
target_link_libraries(viginity-shell-notification PUBLIC viginity-shell-common)
