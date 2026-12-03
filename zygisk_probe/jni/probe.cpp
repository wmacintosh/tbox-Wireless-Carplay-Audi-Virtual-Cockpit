#include <cstring>
#include <unistd.h>
#include <android/log.h>
#include "zygisk.hpp"

class AutoKitProbe : public zygisk::ModuleBase {
public:
    void onLoad(zygisk::Api *api, JNIEnv *env) override {
        api_ = api;
        env_ = env;
    }
    void preAppSpecialize(zygisk::AppSpecializeArgs *args) override {
        const char *name = env_->GetStringUTFChars(args->nice_name, nullptr);
        selected_ = name && std::strcmp(name, "com.suding.speedplay") == 0;
        if (name) env_->ReleaseStringUTFChars(args->nice_name, name);
        // No hooks: unload this probe after specialization for every process.
        api_->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
    }
    void postAppSpecialize(const zygisk::AppSpecializeArgs *) override {
        if (selected_) {
            __android_log_print(ANDROID_LOG_INFO, "TBOX_PROBE",
                "AutoKit probe loaded pid=%d uid=%d abi=%s; no hooks installed",
                getpid(), getuid(), sizeof(void *) == 4 ? "arm32" : "arm64");
        }
    }
    void preServerSpecialize(zygisk::ServerSpecializeArgs *) override {
        api_->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
    }
private:
    zygisk::Api *api_ = nullptr;
    JNIEnv *env_ = nullptr;
    bool selected_ = false;
};

REGISTER_ZYGISK_MODULE(AutoKitProbe)
