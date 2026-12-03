LOCAL_PATH := $(call my-dir)
include $(CLEAR_VARS)
LOCAL_MODULE := tbox_probe
LOCAL_SRC_FILES := probe.cpp diagnostics.cpp
LOCAL_C_INCLUDES := $(LOCAL_PATH)/../../include
LOCAL_CPPFLAGS := -std=c++17 -Wall -Wextra -Werror -fvisibility=hidden -fno-exceptions -fno-rtti -fno-threadsafe-statics
LOCAL_LDLIBS := -llog -ldl
include $(BUILD_SHARED_LIBRARY)
