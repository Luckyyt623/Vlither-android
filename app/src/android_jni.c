#ifdef ANDROID

#include "android_jni.h"
#include "android_path.h"
#include <android/log.h>
#include <android_native_app_glue.h>
#include <jni.h>
#include <limits.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define AJNI_TAG "vlither_jni"
#define AJNI_LOG(...) \
    __android_log_print(ANDROID_LOG_DEBUG, AJNI_TAG, __VA_ARGS__)

extern struct android_app* g_android_app;

void android_jni_capture_sync(bool recording_enabled,
                              bool screenshots_enabled,
                              bool session_active) {
    static bool state_known = false;
    static bool last_recording = false;
    static bool last_screenshots = false;
    static bool last_active = false;
    if (state_known && last_recording == recording_enabled &&
        last_screenshots == screenshots_enabled &&
        last_active == session_active) return;

    if (!g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm || !g_android_app->activity->clazz)
        return;
    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool attached = false;
    jint status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return;
        attached = true;
    } else if (status != JNI_OK || !env) return;

    jclass cls = (*env)->GetObjectClass(env, g_android_app->activity->clazz);
    if (cls && !(*env)->ExceptionCheck(env)) {
        jmethodID mid = (*env)->GetStaticMethodID(
            env, cls, "syncGameplayCapture", "(Landroid/app/Activity;ZZZ)V");
        if (mid && !(*env)->ExceptionCheck(env)) {
            (*env)->CallStaticVoidMethod(
                env, cls, mid, g_android_app->activity->clazz,
                recording_enabled ? JNI_TRUE : JNI_FALSE,
                screenshots_enabled ? JNI_TRUE : JNI_FALSE,
                session_active ? JNI_TRUE : JNI_FALSE);
            if (!(*env)->ExceptionCheck(env)) {
                last_recording = recording_enabled;
                last_screenshots = screenshots_enabled;
                last_active = session_active;
                state_known = true;
            }
        }
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (attached) (*vm)->DetachCurrentThread(vm);
}

static int s_cap_mode = 0;
static bool s_cap_freeze = false;
static long long s_cap_from_ms = 0;
static long long s_cap_to_ms = 0;
static long long s_last_death_ms = 0;

static long long android_jni_cap_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}

/* While a kill screenshot is about to be taken, the HUD (stats, leaderboard,
   minimap) is forced hidden ("Take normal") or shown ("Take with HUD") for a
   short window around the capture, then goes back to the player's own state. */
int android_jni_capture_hud_override(void) {
    if (s_cap_mode == 0) return 0;
    long long now = android_jni_cap_now_ms();
    if (now >= s_cap_from_ms && now <= s_cap_to_ms) return s_cap_mode;
    if (now > s_cap_to_ms) s_cap_mode = 0;
    return 0;
}

int android_jni_capture_freeze_death(void) {
    if (s_cap_mode == 0 || !s_cap_freeze) return 0;
    return android_jni_cap_now_ms() <= s_cap_to_ms;
}

void android_jni_note_snake_death(void) {
    s_last_death_ms = android_jni_cap_now_ms();
}

void android_jni_capture_confirmed_kill(void) {
    if (!g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm || !g_android_app->activity->clazz)
        return;
    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool attached = false;
    jint status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return;
        attached = true;
    } else if (status != JNI_OK || !env) return;

    jclass cls = (*env)->GetObjectClass(env, g_android_app->activity->clazz);
    if (cls && !(*env)->ExceptionCheck(env)) {
        jmethodID mid = (*env)->GetStaticMethodID(
            env, cls, "onConfirmedKill", "(Landroid/app/Activity;I)I");
        if (mid && !(*env)->ExceptionCheck(env)) {
            /* Kotlin returns 0 = off, 1 = take normal, 2 = take with HUD */
            /* ms since the newest snake death, -1 if none in the last 1.5 s */
            long long dnow = android_jni_cap_now_ms();
            jint death_ago = -1;
            if (s_last_death_ms > 0 && dnow >= s_last_death_ms &&
                dnow - s_last_death_ms <= 1500)
                death_ago = (jint)(dnow - s_last_death_ms);
            jint mode = (*env)->CallStaticIntMethod(
                env, cls, mid, g_android_app->activity->clazz, death_ago);
            /* low bits = 1 normal / 2 HUD, 0x10 = "Freeze the snake" chosen */
            int base = (int)(mode & 3);
            bool freeze = (mode & 0x10) != 0;
            if (!(*env)->ExceptionCheck(env) && (base == 1 || base == 2)) {
                long long now = android_jni_cap_now_ms();
                s_cap_mode = base;
                s_cap_freeze = freeze;
                /* Fast screenshot: picture comes sooner, victim is not frozen. */
                s_cap_from_ms = now + (freeze ? 90 : 0);
                s_cap_to_ms = now + (freeze ? 400 : 300);
            }
        }
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (attached) (*vm)->DetachCurrentThread(vm);
}

void android_jni_audio_event(int ev, int arg) {
    if (ev == AJNI_AUDIO_EAT) {

        static long long last_ms = 0;
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        long long now = (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
        if (now - last_ms < 40) return;
        last_ms = now;
    }
    if (!g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm || !g_android_app->activity->clazz)
        return;
    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool attached = false;
    jint status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return;
        attached = true;
    } else if (status != JNI_OK || !env) return;

    jclass cls = (*env)->GetObjectClass(env, g_android_app->activity->clazz);
    if (cls && !(*env)->ExceptionCheck(env)) {
        jmethodID mid = (*env)->GetStaticMethodID(
            env, cls, "onAudioEvent", "(Landroid/app/Activity;II)V");
        if (mid && !(*env)->ExceptionCheck(env))
            (*env)->CallStaticVoidMethod(
                env, cls, mid, g_android_app->activity->clazz, (jint)ev, (jint)arg);
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (attached) (*vm)->DetachCurrentThread(vm);
}

bool android_jni_request_custom_arrow(void) {
    if (!g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm || !g_android_app->activity->clazz)
        return false;
    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool attached = false;
    jint status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return false;
        attached = true;
    } else if (status != JNI_OK || !env) return false;
    bool result = false;
    jclass cls = (*env)->GetObjectClass(env, g_android_app->activity->clazz);
    if (cls && !(*env)->ExceptionCheck(env)) {
        jmethodID mid = (*env)->GetStaticMethodID(
            env, cls, "requestCustomArrow", "(Landroid/app/Activity;)Z");
        if (mid && !(*env)->ExceptionCheck(env))
            result = (*env)->CallStaticBooleanMethod(
                env, cls, mid, g_android_app->activity->clazz) == JNI_TRUE;
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (attached) (*vm)->DetachCurrentThread(vm);
    return result;
}

bool android_jni_request_profile_image(void) {
    if (!g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm || !g_android_app->activity->clazz)
        return false;
    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool attached = false;
    jint status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return false;
        attached = true;
    } else if (status != JNI_OK || !env) return false;
    bool result = false;
    jclass cls = (*env)->GetObjectClass(env, g_android_app->activity->clazz);
    if (cls && !(*env)->ExceptionCheck(env)) {
        jmethodID mid = (*env)->GetStaticMethodID(
            env, cls, "requestProfileImage", "(Landroid/app/Activity;)Z");
        if (mid && !(*env)->ExceptionCheck(env))
            result = (*env)->CallStaticBooleanMethod(
                env, cls, mid, g_android_app->activity->clazz) == JNI_TRUE;
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (attached) (*vm)->DetachCurrentThread(vm);
    return result;
}

bool android_jni_request_custom_background(void) {
    if (!g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm || !g_android_app->activity->clazz)
        return false;
    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool attached = false;
    jint status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return false;
        attached = true;
    } else if (status != JNI_OK || !env) return false;
    bool result = false;
    jclass cls = (*env)->GetObjectClass(env, g_android_app->activity->clazz);
    if (cls && !(*env)->ExceptionCheck(env)) {
        jmethodID mid = (*env)->GetStaticMethodID(
            env, cls, "requestCustomBackground", "(Landroid/app/Activity;)Z");
        if (mid && !(*env)->ExceptionCheck(env))
            result = (*env)->CallStaticBooleanMethod(
                env, cls, mid, g_android_app->activity->clazz) == JNI_TRUE;
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (attached) (*vm)->DetachCurrentThread(vm);
    return result;
}

bool android_jni_request_local_tag_image(void) {
    if (!g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm || !g_android_app->activity->clazz)
        return false;
    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool attached = false;
    jint status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return false;
        attached = true;
    } else if (status != JNI_OK || !env) return false;
    bool result = false;
    jclass cls = (*env)->GetObjectClass(env, g_android_app->activity->clazz);
    if (cls && !(*env)->ExceptionCheck(env)) {
        jmethodID mid = (*env)->GetStaticMethodID(
            env, cls, "requestLocalTagImage", "(Landroid/app/Activity;)Z");
        if (mid && !(*env)->ExceptionCheck(env))
            result = (*env)->CallStaticBooleanMethod(
                env, cls, mid, g_android_app->activity->clazz) == JNI_TRUE;
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (attached) (*vm)->DetachCurrentThread(vm);
    return result;
}

extern void twindow_android_set_orientation_mode(int mode);

bool android_jni_get_kill_screenshot(void) {
    if (!g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm || !g_android_app->activity->clazz)
        return false;
    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool attached = false;
    jint status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return false;
        attached = true;
    } else if (status != JNI_OK || !env) return false;

    bool on = false;
    jclass cls = (*env)->GetObjectClass(env, g_android_app->activity->clazz);
    if (cls && !(*env)->ExceptionCheck(env)) {
        jmethodID mid = (*env)->GetStaticMethodID(
            env, cls, "isKillScreenshotEnabled", "(Landroid/app/Activity;)Z");
        if (mid && !(*env)->ExceptionCheck(env))
            on = (*env)->CallStaticBooleanMethod(
                     env, cls, mid, g_android_app->activity->clazz) == JNI_TRUE;
    }
    if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); on = false; }
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (attached) (*vm)->DetachCurrentThread(vm);
    return on;
}

void android_jni_set_kill_screenshot(bool enabled) {
    if (!g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm || !g_android_app->activity->clazz)
        return;
    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool attached = false;
    jint status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return;
        attached = true;
    } else if (status != JNI_OK || !env) return;

    jclass cls = (*env)->GetObjectClass(env, g_android_app->activity->clazz);
    if (cls && !(*env)->ExceptionCheck(env)) {
        jmethodID mid = (*env)->GetStaticMethodID(
            env, cls, "setKillScreenshotEnabled", "(Landroid/app/Activity;Z)V");
        if (mid && !(*env)->ExceptionCheck(env))
            (*env)->CallStaticVoidMethod(
                env, cls, mid, g_android_app->activity->clazz,
                enabled ? JNI_TRUE : JNI_FALSE);
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (attached) (*vm)->DetachCurrentThread(vm);
}

int android_jni_get_screen_orientation_mode(void) {
    if (!g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm || !g_android_app->activity->clazz)
        return 1;
    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool attached = false;
    jint status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return 1;
        attached = true;
    } else if (status != JNI_OK || !env) return 1;

    int mode = 1;
    jclass cls = (*env)->GetObjectClass(env, g_android_app->activity->clazz);
    if (cls && !(*env)->ExceptionCheck(env)) {
        jmethodID mid = (*env)->GetStaticMethodID(
            env, cls, "getScreenOrientationMode", "(Landroid/app/Activity;)I");
        if (mid && !(*env)->ExceptionCheck(env))
            mode = (int)(*env)->CallStaticIntMethod(
                env, cls, mid, g_android_app->activity->clazz);
    }
    if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); mode = 1; }
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (attached) (*vm)->DetachCurrentThread(vm);
    mode = (mode == 2) ? 2 : 1;
    twindow_android_set_orientation_mode(mode);
    return mode;
}

bool android_jni_set_screen_orientation_mode(int mode) {
    mode = (mode == 2) ? 2 : 1;
    if (!g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm || !g_android_app->activity->clazz)
        return false;
    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool attached = false;
    jint status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return false;
        attached = true;
    } else if (status != JNI_OK || !env) return false;

    bool result = false;
    jclass cls = (*env)->GetObjectClass(env, g_android_app->activity->clazz);
    if (cls && !(*env)->ExceptionCheck(env)) {
        jmethodID mid = (*env)->GetStaticMethodID(
            env, cls, "setScreenOrientationMode", "(Landroid/app/Activity;I)Z");
        if (mid && !(*env)->ExceptionCheck(env))
            result = (*env)->CallStaticBooleanMethod(
                env, cls, mid, g_android_app->activity->clazz, (jint)mode) == JNI_TRUE;
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (attached) (*vm)->DetachCurrentThread(vm);
    if (result) twindow_android_set_orientation_mode(mode);
    return result;
}

static bool android_jni_request_settings_action(const char* method_name) {
    if (!method_name || !g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm || !g_android_app->activity->clazz)
        return false;
    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool attached = false;
    jint status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return false;
        attached = true;
    } else if (status != JNI_OK || !env) return false;

    bool result = false;
    jclass cls = (*env)->GetObjectClass(env, g_android_app->activity->clazz);
    if (cls && !(*env)->ExceptionCheck(env)) {
        jmethodID mid = (*env)->GetStaticMethodID(
            env, cls, method_name, "(Landroid/app/Activity;)Z");
        if (mid && !(*env)->ExceptionCheck(env))
            result = (*env)->CallStaticBooleanMethod(
                env, cls, mid, g_android_app->activity->clazz) == JNI_TRUE;
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (attached) (*vm)->DetachCurrentThread(vm);
    return result;
}

/* Saves the server-joining log text as a .txt file the player can share.
   Kotlin side shows a toast with the location. */
bool android_jni_save_log_text(const char* text) {
    if (!text || !g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm || !g_android_app->activity->clazz)
        return false;
    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool attached = false;
    jint status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return false;
        attached = true;
    } else if (status != JNI_OK || !env) return false;

    bool result = false;
    jclass cls = (*env)->GetObjectClass(env, g_android_app->activity->clazz);
    if (cls && !(*env)->ExceptionCheck(env)) {
        jmethodID mid = (*env)->GetStaticMethodID(
            env, cls, "saveLogUtf8", "(Landroid/app/Activity;[B)Z");
        if (mid && !(*env)->ExceptionCheck(env)) {
            size_t length = strlen(text);
            if (length > 1048576u) length = 1048576u;
            jbyteArray bytes = (*env)->NewByteArray(env, (jsize)length);
            if (bytes && !(*env)->ExceptionCheck(env)) {
                if (length > 0)
                    (*env)->SetByteArrayRegion(env, bytes, 0, (jsize)length,
                                               (const jbyte*)text);
                if (!(*env)->ExceptionCheck(env))
                    result = (*env)->CallStaticBooleanMethod(
                        env, cls, mid, g_android_app->activity->clazz,
                        bytes) == JNI_TRUE;
                (*env)->DeleteLocalRef(env, bytes);
            }
        }
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (attached) (*vm)->DetachCurrentThread(vm);
    return result;
}

bool android_jni_request_settings_backup(void) {
    return android_jni_request_settings_action("requestSettingsBackup");
}

bool android_jni_request_settings_restore(void) {
    return android_jni_request_settings_action("requestSettingsRestore");
}

static int android_jni_read_i32_le(const unsigned char* bytes) {
    return (int)((unsigned int)bytes[0] |
                 ((unsigned int)bytes[1] << 8) |
                 ((unsigned int)bytes[2] << 16) |
                 ((unsigned int)bytes[3] << 24));
}

bool android_jni_poll_ime_event(android_ime_event* out_event) {
    if (!out_event) return false;
    memset(out_event, 0, sizeof(*out_event));

    if (!g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm || !g_android_app->activity->clazz) {
        return false;
    }

    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool did_attach = false;
    bool have_event = false;
    jclass cls = NULL;
    jbyteArray packet = NULL;
    jbyte* packet_bytes = NULL;

    int status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK)
            return false;
        did_attach = true;
    } else if (status != JNI_OK || !env) {
        return false;
    }

    cls = (*env)->GetObjectClass(env, g_android_app->activity->clazz);
    if (!cls || (*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        goto ime_poll_cleanup;
    }

    jmethodID mid = (*env)->GetStaticMethodID(
        env, cls, "pollImeEvent", "(Landroid/app/Activity;)[B");
    if (!mid || (*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        goto ime_poll_cleanup;
    }

    packet = (jbyteArray)(*env)->CallStaticObjectMethod(
        env, cls, mid, g_android_app->activity->clazz);
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        packet = NULL;
        goto ime_poll_cleanup;
    }
    if (!packet) goto ime_poll_cleanup;

    jsize len = (*env)->GetArrayLength(env, packet);
    if (len <= 0 || len > 65541) goto ime_poll_cleanup;

    packet_bytes = (*env)->GetByteArrayElements(env, packet, NULL);
    if (!packet_bytes || (*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        packet_bytes = NULL;
        goto ime_poll_cleanup;
    }

    const unsigned char* bytes = (const unsigned char*)packet_bytes;
    if (bytes[0] == ANDROID_IME_EVENT_TEXT && len > 1) {
        size_t text_len = (size_t)len - 1u;
        char* copy = (char*)malloc(text_len + 1u);
        if (copy) {
            memcpy(copy, bytes + 1, text_len);
            copy[text_len] = '\0';
            out_event->type = ANDROID_IME_EVENT_TEXT;
            out_event->text = copy;
            have_event = true;
        }
    } else if (bytes[0] == ANDROID_IME_EVENT_KEY && len == 13) {
        out_event->type = ANDROID_IME_EVENT_KEY;
        out_event->keycode = android_jni_read_i32_le(bytes + 1);
        out_event->action = android_jni_read_i32_le(bytes + 5);
        out_event->meta_state = android_jni_read_i32_le(bytes + 9);
        have_event = true;
    } else if (bytes[0] == ANDROID_IME_EVENT_COMPOSITION && len >= 5) {
        size_t text_len = (size_t)len - 5u;
        char* copy = (char*)malloc(text_len + 1u);
        if (copy) {
            if (text_len > 0) memcpy(copy, bytes + 5, text_len);
            copy[text_len] = '\0';
            out_event->type = ANDROID_IME_EVENT_COMPOSITION;
            out_event->text = copy;
            out_event->replace_codepoints =
                android_jni_read_i32_le(bytes + 1);
            if (out_event->replace_codepoints < 0)
                out_event->replace_codepoints = 0;
            if (out_event->replace_codepoints > 4096)
                out_event->replace_codepoints = 4096;
            have_event = true;
        }
    }

ime_poll_cleanup:
    if (packet_bytes) {
        (*env)->ReleaseByteArrayElements(env, packet, packet_bytes, JNI_ABORT);
    }
    if (packet) (*env)->DeleteLocalRef(env, packet);
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (did_attach) (*vm)->DetachCurrentThread(vm);
    return have_event;
}

void android_jni_release_ime_event(android_ime_event* event) {
    if (!event) return;
    free(event->text);
    memset(event, 0, sizeof(*event));
}

void android_jni_notify_game_ready(void) {
    if (!g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm) {
        AJNI_LOG("notify_game_ready: g_android_app not ready");
        return;
    }

    JavaVM*  vm  = g_android_app->activity->vm;
    jobject  obj = g_android_app->activity->clazz;
    JNIEnv*  env = NULL;
    bool did_attach = false;

    int status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) {
            AJNI_LOG("notify_game_ready: AttachCurrentThread failed");
            return;
        }
        did_attach = true;
    } else if (status != JNI_OK || !env) {
        AJNI_LOG("notify_game_ready: GetEnv failed status=%d", status);
        return;
    }

    jclass cls = (*env)->FindClass(env, "com/vlither/GameActivity");
    if (!cls) {
        AJNI_LOG("notify_game_ready: GameActivity class not found");
        (*env)->ExceptionClear(env);
        goto cleanup2;
    }

    {
        jmethodID mid = (*env)->GetStaticMethodID(
            env, cls, "notifyGameReady", "(Landroid/app/Activity;)V");
        if (!mid) {
            AJNI_LOG("notify_game_ready: method not found");
            (*env)->ExceptionClear(env);
            goto cleanup2;
        }
        (*env)->CallStaticVoidMethod(env, cls, mid, obj);
        if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    }

cleanup2:
    if (did_attach) (*vm)->DetachCurrentThread(vm);
}

void android_jni_open_url(const char* url) {
    if (!g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm) {
        AJNI_LOG("open_url: g_android_app not ready");
        return;
    }

    JavaVM*  vm  = g_android_app->activity->vm;
    jobject  act = g_android_app->activity->clazz;
    JNIEnv*  env = NULL;
    bool did_attach = false;

    int status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) {
            AJNI_LOG("open_url: AttachCurrentThread failed");
            return;
        }
        did_attach = true;
    } else if (status != JNI_OK || !env) {
        AJNI_LOG("open_url: GetEnv failed status=%d", status);
        return;
    }

    jclass  uri_cls    = (*env)->FindClass(env, "android/net/Uri");
    jclass  intent_cls = (*env)->FindClass(env, "android/content/Intent");
    if (!uri_cls || !intent_cls) {
        AJNI_LOG("open_url: class lookup failed");
        (*env)->ExceptionClear(env);
        goto ou_cleanup;
    }

    {

        jmethodID uri_parse = (*env)->GetStaticMethodID(
            env, uri_cls, "parse",
            "(Ljava/lang/String;)Landroid/net/Uri;");
        jstring url_jstr = (*env)->NewStringUTF(env, url);
        jobject uri = (*env)->CallStaticObjectMethod(
            env, uri_cls, uri_parse, url_jstr);
        (*env)->DeleteLocalRef(env, url_jstr);
        if (!uri || (*env)->ExceptionCheck(env)) {
            AJNI_LOG("open_url: Uri.parse failed");
            (*env)->ExceptionClear(env);
            goto ou_cleanup;
        }

        jfieldID av_fid = (*env)->GetStaticFieldID(
            env, intent_cls, "ACTION_VIEW", "Ljava/lang/String;");
        jstring action_view = (jstring)(*env)->GetStaticObjectField(
            env, intent_cls, av_fid);

        jmethodID ctor = (*env)->GetMethodID(
            env, intent_cls, "<init>",
            "(Ljava/lang/String;Landroid/net/Uri;)V");
        jobject intent = (*env)->NewObject(
            env, intent_cls, ctor, action_view, uri);
        if (!intent || (*env)->ExceptionCheck(env)) {
            AJNI_LOG("open_url: Intent ctor failed");
            (*env)->ExceptionClear(env);
            goto ou_cleanup;
        }

        jclass act_cls = (*env)->GetObjectClass(env, act);
        jmethodID sa   = (*env)->GetMethodID(
            env, act_cls, "startActivity",
            "(Landroid/content/Intent;)V");
        (*env)->CallVoidMethod(env, act, sa, intent);
        if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);

        (*env)->DeleteLocalRef(env, intent);
        (*env)->DeleteLocalRef(env, uri);
    }

ou_cleanup:
    if (did_attach) (*vm)->DetachCurrentThread(vm);
}

void android_jni_open_webview(const char* url) {
    if (!g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm || !g_android_app->activity->clazz)
        return;
    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool attached = false;
    jint status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return;
        attached = true;
    } else if (status != JNI_OK || !env) return;

    jclass cls = (*env)->GetObjectClass(env, g_android_app->activity->clazz);
    if (cls && !(*env)->ExceptionCheck(env)) {
        jmethodID mid = (*env)->GetStaticMethodID(
            env, cls, "openTagsStore",
            "(Landroid/app/Activity;Ljava/lang/String;)Z");
        if (mid && !(*env)->ExceptionCheck(env)) {
            jstring url_jstr = (*env)->NewStringUTF(env, url);
            (*env)->CallStaticBooleanMethod(
                env, cls, mid, g_android_app->activity->clazz, url_jstr);
            (*env)->DeleteLocalRef(env, url_jstr);
        }
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (attached) (*vm)->DetachCurrentThread(vm);
}

void android_jni_open_audio_settings(void) {
    if (!g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm || !g_android_app->activity->clazz)
        return;
    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool attached = false;
    jint status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return;
        attached = true;
    } else if (status != JNI_OK || !env) return;

    jclass cls = (*env)->GetObjectClass(env, g_android_app->activity->clazz);
    if (cls && !(*env)->ExceptionCheck(env)) {
        jmethodID mid = (*env)->GetStaticMethodID(
            env, cls, "openAudioSettings", "(Landroid/app/Activity;)Z");
        if (mid && !(*env)->ExceptionCheck(env))
            (*env)->CallStaticBooleanMethod(
                env, cls, mid, g_android_app->activity->clazz);
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (attached) (*vm)->DetachCurrentThread(vm);
}

void android_jni_open_screenshots(void) {
    if (!g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm || !g_android_app->activity->clazz)
        return;
    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool attached = false;
    jint status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return;
        attached = true;
    } else if (status != JNI_OK || !env) return;

    jclass cls = (*env)->GetObjectClass(env, g_android_app->activity->clazz);
    if (cls && !(*env)->ExceptionCheck(env)) {
        jmethodID mid = (*env)->GetStaticMethodID(
            env, cls, "openScreenshots", "(Landroid/app/Activity;)Z");
        if (mid && !(*env)->ExceptionCheck(env))
            (*env)->CallStaticBooleanMethod(
                env, cls, mid, g_android_app->activity->clazz);
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (attached) (*vm)->DetachCurrentThread(vm);
}

static jbyteArray android_jni_utf8_bytes(JNIEnv* env, const char* text,
                                        size_t max_len) {
    if (!env) return NULL;
    if (!text) text = "";
    size_t length = strlen(text);
    if (length > max_len) length = max_len;
    jbyteArray bytes = (*env)->NewByteArray(env, (jsize)length);
    if (!bytes || (*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        return NULL;
    }
    if (length > 0) {
        (*env)->SetByteArrayRegion(env, bytes, 0, (jsize)length,
                                  (const jbyte*)text);
        if ((*env)->ExceptionCheck(env)) {
            (*env)->ExceptionClear(env);
            (*env)->DeleteLocalRef(env, bytes);
            return NULL;
        }
    }
    return bytes;
}

unsigned char* android_jni_decode_asset_rgba(const char* asset_path,
                                             int* width, int* height) {
    if (width) *width = 0;
    if (height) *height = 0;
    if (!asset_path || !width || !height || !g_android_app ||
        !g_android_app->activity || !g_android_app->activity->vm ||
        !g_android_app->activity->clazz) return NULL;

    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool did_attach = false;
    unsigned char* rgba = NULL;
    jclass cls = NULL;
    jbyteArray path_bytes = NULL;
    jbyteArray packet = NULL;
    jbyte* packet_bytes = NULL;

    int status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return NULL;
        did_attach = true;
    } else if (status != JNI_OK || !env) {
        return NULL;
    }

    cls = (*env)->GetObjectClass(env, g_android_app->activity->clazz);
    if (!cls || (*env)->ExceptionCheck(env)) goto decode_cleanup;
    jmethodID mid = (*env)->GetStaticMethodID(
        env, cls, "decodeAssetRgba", "(Landroid/app/Activity;[B)[B");
    if (!mid || (*env)->ExceptionCheck(env)) goto decode_cleanup;

    path_bytes = android_jni_utf8_bytes(env, asset_path, 1024);
    if (!path_bytes) goto decode_cleanup;
    packet = (jbyteArray)(*env)->CallStaticObjectMethod(
        env, cls, mid, g_android_app->activity->clazz, path_bytes);
    if ((*env)->ExceptionCheck(env) || !packet) goto decode_cleanup;

    jsize packet_len = (*env)->GetArrayLength(env, packet);
    if (packet_len < 12) goto decode_cleanup;
    packet_bytes = (*env)->GetByteArrayElements(env, packet, NULL);
    if (!packet_bytes || (*env)->ExceptionCheck(env)) goto decode_cleanup;

    int decoded_w = android_jni_read_i32_le((const unsigned char*)packet_bytes);
    int decoded_h = android_jni_read_i32_le((const unsigned char*)packet_bytes + 4);
    if (decoded_w <= 0 || decoded_h <= 0 || decoded_w > 4096 || decoded_h > 4096)
        goto decode_cleanup;
    size_t pixel_bytes = (size_t)decoded_w * (size_t)decoded_h * 4u;
    if (pixel_bytes > (size_t)packet_len - 8u) goto decode_cleanup;

    rgba = (unsigned char*)malloc(pixel_bytes);
    if (!rgba) goto decode_cleanup;
    memcpy(rgba, (const unsigned char*)packet_bytes + 8, pixel_bytes);
    *width = decoded_w;
    *height = decoded_h;

decode_cleanup:
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (packet_bytes)
        (*env)->ReleaseByteArrayElements(env, packet, packet_bytes, JNI_ABORT);
    if (packet) (*env)->DeleteLocalRef(env, packet);
    if (path_bytes) (*env)->DeleteLocalRef(env, path_bytes);
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (did_attach) (*vm)->DetachCurrentThread(vm);
    return rgba;
}

unsigned char* android_jni_decode_image_rgba(const unsigned char* encoded,
                                             size_t encoded_size,
                                             int* width, int* height) {
    if (width) *width = 0;
    if (height) *height = 0;
    if (!encoded || encoded_size == 0 || encoded_size > 16u * 1024u * 1024u ||
        encoded_size > (size_t)INT_MAX || !width || !height ||
        !g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm || !g_android_app->activity->clazz)
        return NULL;

    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool did_attach = false;
    unsigned char* rgba = NULL;
    jclass cls = NULL;
    jbyteArray encoded_bytes = NULL;
    jbyteArray packet = NULL;
    jbyte* packet_bytes = NULL;

    int status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return NULL;
        did_attach = true;
    } else if (status != JNI_OK || !env) {
        return NULL;
    }

    cls = (*env)->GetObjectClass(env, g_android_app->activity->clazz);
    if (!cls || (*env)->ExceptionCheck(env)) goto decode_image_cleanup;
    jmethodID mid = (*env)->GetStaticMethodID(
        env, cls, "decodeImageRgba", "(Landroid/app/Activity;[B)[B");
    if (!mid || (*env)->ExceptionCheck(env)) goto decode_image_cleanup;

    encoded_bytes = (*env)->NewByteArray(env, (jsize)encoded_size);
    if (!encoded_bytes || (*env)->ExceptionCheck(env)) goto decode_image_cleanup;
    (*env)->SetByteArrayRegion(env, encoded_bytes, 0, (jsize)encoded_size,
                              (const jbyte*)encoded);
    if ((*env)->ExceptionCheck(env)) goto decode_image_cleanup;

    packet = (jbyteArray)(*env)->CallStaticObjectMethod(
        env, cls, mid, g_android_app->activity->clazz, encoded_bytes);
    if ((*env)->ExceptionCheck(env) || !packet) goto decode_image_cleanup;

    jsize packet_len = (*env)->GetArrayLength(env, packet);
    if (packet_len < 12) goto decode_image_cleanup;
    packet_bytes = (*env)->GetByteArrayElements(env, packet, NULL);
    if (!packet_bytes || (*env)->ExceptionCheck(env)) goto decode_image_cleanup;

    int decoded_w = android_jni_read_i32_le((const unsigned char*)packet_bytes);
    int decoded_h = android_jni_read_i32_le((const unsigned char*)packet_bytes + 4);
    if (decoded_w <= 0 || decoded_h <= 0 || decoded_w > 4096 || decoded_h > 4096)
        goto decode_image_cleanup;
    size_t pixel_bytes = (size_t)decoded_w * (size_t)decoded_h * 4u;
    if (pixel_bytes > (size_t)packet_len - 8u) goto decode_image_cleanup;

    rgba = (unsigned char*)malloc(pixel_bytes);
    if (!rgba) goto decode_image_cleanup;
    memcpy(rgba, (const unsigned char*)packet_bytes + 8, pixel_bytes);
    *width = decoded_w;
    *height = decoded_h;

decode_image_cleanup:
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (packet_bytes)
        (*env)->ReleaseByteArrayElements(env, packet, packet_bytes, JNI_ABORT);
    if (packet) (*env)->DeleteLocalRef(env, packet);
    if (encoded_bytes) (*env)->DeleteLocalRef(env, encoded_bytes);
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (did_attach) (*vm)->DetachCurrentThread(vm);
    return rgba;
}

bool android_jni_schedule_event_notification(const char* event_id,
                                             const char* event_name,
                                             const char* server_ip,
                                             long long start_at_ms) {
    if (!event_id || !event_id[0] || start_at_ms <= 0 || !g_android_app ||
        !g_android_app->activity || !g_android_app->activity->vm ||
        !g_android_app->activity->clazz) return false;

    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool did_attach = false;
    bool scheduled = false;
    jclass cls = NULL;
    jbyteArray id_bytes = NULL, name_bytes = NULL, ip_bytes = NULL;
    int status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return false;
        did_attach = true;
    } else if (status != JNI_OK || !env) {
        return false;
    }

    cls = (*env)->GetObjectClass(env, g_android_app->activity->clazz);
    if (!cls || (*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        goto event_schedule_cleanup;
    }
    jmethodID mid = (*env)->GetStaticMethodID(
        env, cls, "scheduleEventNotification",
        "(Landroid/app/Activity;[B[B[BJ)I");
    if (!mid || (*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        goto event_schedule_cleanup;
    }
    id_bytes = android_jni_utf8_bytes(env, event_id, 64);
    name_bytes = android_jni_utf8_bytes(env, event_name, 192);
    ip_bytes = android_jni_utf8_bytes(env, server_ip, 32);
    if (!id_bytes || !name_bytes || !ip_bytes) goto event_schedule_cleanup;
    jint result = (*env)->CallStaticIntMethod(
        env, cls, mid, g_android_app->activity->clazz,
        id_bytes, name_bytes, ip_bytes, (jlong)start_at_ms);
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
    } else {
        scheduled = result > 0;
    }

event_schedule_cleanup:
    if (id_bytes) (*env)->DeleteLocalRef(env, id_bytes);
    if (name_bytes) (*env)->DeleteLocalRef(env, name_bytes);
    if (ip_bytes) (*env)->DeleteLocalRef(env, ip_bytes);
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (did_attach) (*vm)->DetachCurrentThread(vm);
    return scheduled;
}

void android_jni_cancel_event_notification(const char* event_id) {
    if (!event_id || !event_id[0] || !g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm || !g_android_app->activity->clazz) return;
    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool did_attach = false;
    jclass cls = NULL;
    jbyteArray id_bytes = NULL;
    int status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return;
        did_attach = true;
    } else if (status != JNI_OK || !env) {
        return;
    }
    cls = (*env)->GetObjectClass(env, g_android_app->activity->clazz);
    if (!cls || (*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        goto event_cancel_cleanup;
    }
    jmethodID mid = (*env)->GetStaticMethodID(
        env, cls, "cancelEventNotification", "(Landroid/app/Activity;[B)V");
    if (!mid || (*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        goto event_cancel_cleanup;
    }
    id_bytes = android_jni_utf8_bytes(env, event_id, 64);
    if (!id_bytes) goto event_cancel_cleanup;
    (*env)->CallStaticVoidMethod(env, cls, mid,
        g_android_app->activity->clazz, id_bytes);
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);

event_cancel_cleanup:
    if (id_bytes) (*env)->DeleteLocalRef(env, id_bytes);
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (did_attach) (*vm)->DetachCurrentThread(vm);
}

void android_jni_show_local_notification(const char* title, const char* body) {
    if (!title || !title[0] || !g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm || !g_android_app->activity->clazz)
        return;
    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool did_attach = false;
    jclass cls = NULL;
    jbyteArray title_bytes = NULL, body_bytes = NULL;
    int status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return;
        did_attach = true;
    } else if (status != JNI_OK || !env) {
        return;
    }
    cls = (*env)->GetObjectClass(env, g_android_app->activity->clazz);
    if (!cls || (*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        goto notif_cleanup;
    }
    jmethodID mid = (*env)->GetStaticMethodID(
        env, cls, "showLocalNotification",
        "(Landroid/app/Activity;[B[B)V");
    if (!mid || (*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        goto notif_cleanup;
    }
    title_bytes = android_jni_utf8_bytes(env, title, 96);
    body_bytes = android_jni_utf8_bytes(env, body ? body : "", 240);
    if (!title_bytes || !body_bytes) goto notif_cleanup;
    (*env)->CallStaticVoidMethod(env, cls, mid, g_android_app->activity->clazz,
                                 title_bytes, body_bytes);
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
notif_cleanup:
    if (title_bytes) (*env)->DeleteLocalRef(env, title_bytes);
    if (body_bytes) (*env)->DeleteLocalRef(env, body_bytes);
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (did_attach) (*vm)->DetachCurrentThread(vm);
}

void android_jni_set_text_input_active(bool active) {
    if (!g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm) {
        return;
    }

    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool did_attach = false;

    int status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK)
            return;
        did_attach = true;
    } else if (status != JNI_OK || !env) {
        return;
    }

    jclass cls = (*env)->GetObjectClass(
        env, g_android_app->activity->clazz);
    if (!cls || (*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        goto text_input_cleanup;
    }

    jmethodID mid = (*env)->GetStaticMethodID(
        env, cls, "setTextInputActive", "(Landroid/app/Activity;Z)V");
    if (!mid || (*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        goto text_input_cleanup;
    }

    (*env)->CallStaticVoidMethod(env, cls, mid,
        g_android_app->activity->clazz, active ? JNI_TRUE : JNI_FALSE);
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);

text_input_cleanup:
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (did_attach) (*vm)->DetachCurrentThread(vm);
}

bool android_jni_enqueue_clipboard_paste(void) {
    if (!g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm || !g_android_app->activity->clazz) {
        return false;
    }

    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool did_attach = false;
    bool queued = false;
    jclass cls = NULL;

    int status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK)
            return false;
        did_attach = true;
    } else if (status != JNI_OK || !env) {
        return false;
    }

    cls = (*env)->GetObjectClass(env, g_android_app->activity->clazz);
    if (!cls || (*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        goto enqueue_paste_cleanup;
    }

    jmethodID mid = (*env)->GetStaticMethodID(
        env, cls, "enqueueClipboardPaste", "(Landroid/app/Activity;)Z");
    if (!mid || (*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        goto enqueue_paste_cleanup;
    }

    queued = (*env)->CallStaticBooleanMethod(
        env, cls, mid, g_android_app->activity->clazz) == JNI_TRUE;
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        queued = false;
    }

enqueue_paste_cleanup:
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (did_attach) (*vm)->DetachCurrentThread(vm);
    return queued;
}

const char* android_jni_get_clipboard_text(void) {
    static char* clipboard_cache = NULL;
    static size_t clipboard_capacity = 0;
    static const char empty[] = "";

    if (!g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm) {
        return empty;
    }

    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool did_attach = false;

    int status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK)
            return empty;
        did_attach = true;
    } else if (status != JNI_OK || !env) {
        return empty;
    }

    const char* result = empty;
    jclass cls = (*env)->GetObjectClass(
        env, g_android_app->activity->clazz);
    if (!cls || (*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        goto clipboard_get_cleanup;
    }

    jmethodID mid = (*env)->GetStaticMethodID(
        env, cls, "getClipboardUtf8", "(Landroid/app/Activity;)[B");
    if (!mid || (*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        goto clipboard_get_cleanup;
    }

    jbyteArray bytes = (jbyteArray)(*env)->CallStaticObjectMethod(
        env, cls, mid, g_android_app->activity->clazz);
    if (!bytes || (*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        goto clipboard_get_cleanup;
    }

    jsize len = (*env)->GetArrayLength(env, bytes);
    if (len < 0) len = 0;
    if (len > 1048576) len = 1048576;
    size_t needed = (size_t)len + 1u;
    if (needed > clipboard_capacity) {
        size_t new_capacity = needed < 256u ? 256u : needed;
        char* new_cache = (char*)realloc(clipboard_cache, new_capacity);
        if (new_cache) {
            clipboard_cache = new_cache;
            clipboard_capacity = new_capacity;
        }
    }

    if (clipboard_cache && needed <= clipboard_capacity) {
        if (len > 0) {
            (*env)->GetByteArrayRegion(
                env, bytes, 0, len, (jbyte*)clipboard_cache);
        }
        if (!(*env)->ExceptionCheck(env)) {
            clipboard_cache[len] = '\0';
            result = clipboard_cache;
        } else {
            (*env)->ExceptionClear(env);
        }
    }
    (*env)->DeleteLocalRef(env, bytes);

clipboard_get_cleanup:
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (did_attach) (*vm)->DetachCurrentThread(vm);
    return result;
}

void android_jni_set_clipboard_text(const char* text) {
    if (!text || !g_android_app || !g_android_app->activity ||
        !g_android_app->activity->vm) {
        return;
    }

    JavaVM* vm = g_android_app->activity->vm;
    JNIEnv* env = NULL;
    bool did_attach = false;

    int status = (*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK)
            return;
        did_attach = true;
    } else if (status != JNI_OK || !env) {
        return;
    }

    jclass cls = (*env)->GetObjectClass(
        env, g_android_app->activity->clazz);
    if (!cls || (*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        goto clipboard_set_cleanup;
    }

    jmethodID mid = (*env)->GetStaticMethodID(
        env, cls, "setClipboardUtf8", "(Landroid/app/Activity;[B)V");
    if (!mid || (*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        goto clipboard_set_cleanup;
    }

    size_t length = strlen(text);
    if (length > 1048576u) length = 1048576u;
    jbyteArray bytes = (*env)->NewByteArray(env, (jsize)length);
    if (!bytes || (*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        goto clipboard_set_cleanup;
    }
    if (length > 0) {
        (*env)->SetByteArrayRegion(
            env, bytes, 0, (jsize)length, (const jbyte*)text);
    }
    if (!(*env)->ExceptionCheck(env)) {
        (*env)->CallStaticVoidMethod(
            env, cls, mid, g_android_app->activity->clazz, bytes);
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->DeleteLocalRef(env, bytes);

clipboard_set_cleanup:
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (did_attach) (*vm)->DetachCurrentThread(vm);
}

#endif
