// JNI surface between the Android launcher/overlay and the native host.
//
// The activity owns the window and draws the on-screen controls; the engine
// owns the layout, the gesture rules and the pad state. Only coordinates,
// small float snapshots and layout text cross this boundary, and none of it
// happens inside the engine's frame loop: the overlay pushes pointers as they
// arrive and reads one snapshot per draw.
#include "q_shared.h"
#include "qcommon.h"
#include "host.h"
#include "touch.h"
#include "quality.h"
#include <jni.h>

// compat.h is force-included into every translation unit; ALICE_EXPORT is the
// port's own visibility("default") marker, used here so the JNI table cannot
// end up hidden behind -fvisibility=hidden.

#define BRIDGE(fn) Java_dev_banteg_alice_NativeBridge_##fn

// video.c owns the renderer counters; the JNI layer only formats them for the
// overlay (see AliceAndroidRenderStats).
const char *AliceAndroidRenderStats(void);

static void copy_string(JNIEnv *env, jstring value, char *out, size_t size) {
    out[0] = 0;
    if (!value) return;
    const char *text = (*env)->GetStringUTFChars(env, value, NULL);
    if (!text) return;
    SDL_strlcpy(out, text, size);
    (*env)->ReleaseStringUTFChars(env, value, text);
}

JNIEXPORT ALICE_EXPORT void JNICALL BRIDGE(setScreen)(JNIEnv *env, jclass type, jint width, jint height) {
    (void)env;
    (void)type;
    AliceTouchResize(width, height);
}

JNIEXPORT ALICE_EXPORT void JNICALL BRIDGE(setInsets)(JNIEnv *env, jclass type, jint left, jint top,
                                        jint right, jint bottom) {
    (void)env;
    (void)type;
    AliceTouchInsets(left, top, right, bottom);
}

JNIEXPORT ALICE_EXPORT void JNICALL BRIDGE(pointer)(JNIEnv *env, jclass type, jint action, jint id,
                                      jfloat x, jfloat y) {
    (void)env;
    (void)type;
    AliceTouchEvent(action, id, x, y);
}

JNIEXPORT ALICE_EXPORT void JNICALL BRIDGE(releaseAll)(JNIEnv *env, jclass type) {
    (void)env;
    (void)type;
    AliceTouchReleaseAll();
}

JNIEXPORT ALICE_EXPORT jint JNICALL BRIDGE(snapshot)(JNIEnv *env, jclass type, jfloatArray values) {
    (void)type;
    if (!values) return 0;
    jsize length = (*env)->GetArrayLength(env, values);
    float buffer[TOUCH_SNAPSHOT_HEADER + TL_COUNT * TOUCH_SNAPSHOT_STRIDE];
    int needed = AliceTouchSnapshot(buffer, (int)SDL_arraysize(buffer));
    if (needed > (int)length) return needed;
    (*env)->SetFloatArrayRegion(env, values, 0, needed, buffer);
    return needed;
}

JNIEXPORT ALICE_EXPORT jstring JNICALL BRIDGE(layout)(JNIEnv *env, jclass type) {
    (void)type;
    char text[2048];
    if (!AliceTouchGetLayout(text, sizeof(text))) return NULL;
    return (*env)->NewStringUTF(env, text);
}

JNIEXPORT ALICE_EXPORT jboolean JNICALL BRIDGE(setLayout)(JNIEnv *env, jclass type, jstring text) {
    (void)type;
    char buffer[2048];
    copy_string(env, text, buffer, sizeof(buffer));
    return AliceTouchSetLayout(buffer) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT ALICE_EXPORT void JNICALL BRIDGE(preset)(JNIEnv *env, jclass type, jint preset) {
    (void)env;
    (void)type;
    AliceTouchPreset(preset);
}

JNIEXPORT ALICE_EXPORT void JNICALL BRIDGE(editBegin)(JNIEnv *env, jclass type) {
    (void)env;
    (void)type;
    AliceTouchEditBegin();
}

JNIEXPORT ALICE_EXPORT jboolean JNICALL BRIDGE(editPick)(JNIEnv *env, jclass type, jfloat x, jfloat y) {
    (void)env;
    (void)type;
    return AliceTouchEditPick(x, y) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT ALICE_EXPORT jboolean JNICALL BRIDGE(editDrag)(JNIEnv *env, jclass type, jfloat dx, jfloat dy) {
    (void)env;
    (void)type;
    return AliceTouchEditDrag(dx, dy) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT ALICE_EXPORT jboolean JNICALL BRIDGE(editScale)(JNIEnv *env, jclass type, jfloat factor) {
    (void)env;
    (void)type;
    return AliceTouchEditScale(factor) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT ALICE_EXPORT jboolean JNICALL BRIDGE(editOpacity)(JNIEnv *env, jclass type, jfloat opacity) {
    (void)env;
    (void)type;
    return AliceTouchEditOpacity(opacity) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT ALICE_EXPORT jboolean JNICALL BRIDGE(editReset)(JNIEnv *env, jclass type) {
    (void)env;
    (void)type;
    return AliceTouchEditReset() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT ALICE_EXPORT void JNICALL BRIDGE(editEnd)(JNIEnv *env, jclass type) {
    (void)env;
    (void)type;
    AliceTouchEditEnd();
}

JNIEXPORT ALICE_EXPORT jint JNICALL BRIDGE(selected)(JNIEnv *env, jclass type) {
    (void)env;
    (void)type;
    return AliceTouchSelected();
}

JNIEXPORT ALICE_EXPORT jstring JNICALL BRIDGE(controlLabel)(JNIEnv *env, jclass type, jint control) {
    (void)type;
    if (control < 0 || control >= TL_COUNT) return NULL;
    return (*env)->NewStringUTF(env, tl_control_label(control));
}

// What the renderer has actually submitted this run, so a screenshot of the
// overlay carries the numbers that tell "the engine draws nothing" from "the
// engine draws and the picture is lost".
JNIEXPORT ALICE_EXPORT jstring JNICALL BRIDGE(renderStats)(JNIEnv *env, jclass type) {
    (void)type;
    return (*env)->NewStringUTF(env, AliceAndroidRenderStats());
}

JNIEXPORT ALICE_EXPORT jfloat JNICALL BRIDGE(renderScale)(JNIEnv *env, jclass type) {
    (void)env;
    (void)type;
    return AliceTouchRenderScale();
}

JNIEXPORT ALICE_EXPORT jint JNICALL BRIDGE(qualityTier)(JNIEnv *env, jclass type) {
    (void)env;
    (void)type;
    return AliceTouchQualityTier();
}
