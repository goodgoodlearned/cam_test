idf_component_register(
    SRCS "svc_gesture.cpp"
    INCLUDE_DIRS "include"
    REQUIRES svc_camera
    PRIV_REQUIRES esp-dl hand_detect hand_gesture_recognition
)
