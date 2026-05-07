#include <jni.h>
#include <stdlib.h>
#include <stdint.h>

#include "SkString.h"

#if defined(SK_GL) && defined(__linux__)
#include <GL/glx.h>
#include <X11/Xlib.h>
#endif

extern "C" JNIEXPORT void JNICALL Java_org_jetbrains_skiko_tests_TestHelpersKt__1nFillByteArrayOf5
(JNIEnv* env, jclass jclass, jbyteArray jbarray) {
    jbyte *result_bytes = env->GetByteArrayElements(jbarray, NULL);
    result_bytes[0] = 1;
    result_bytes[1] = 2;
    result_bytes[2] = 3;
    result_bytes[3] = 4;
    result_bytes[4] = 5;
    env->ReleaseByteArrayElements(jbarray, result_bytes, 0);
}

extern "C" JNIEXPORT void JNICALL Java_org_jetbrains_skiko_tests_TestHelpersKt__1nFillFloatArrayOf5
(JNIEnv* env, jclass jclass, jfloatArray jfarray) {
    jfloat *result_float = env->GetFloatArrayElements(jfarray, NULL);
    result_float[0] = 0.0;
    result_float[1] = 1.1;
    result_float[2] = 2.2;
    result_float[3] = 3.3;
    result_float[4] = -4.4;
    env->ReleaseFloatArrayElements(jfarray, result_float, 0);
}

extern "C" JNIEXPORT void JNICALL Java_org_jetbrains_skiko_tests_TestHelpersKt__1nFillShortArrayOf5
(JNIEnv* env, jclass jclass, jshortArray jsarray) {
    jshort *result_short = env->GetShortArrayElements(jsarray, NULL);
    result_short[0] = 0;
    result_short[1] = 1;
    result_short[2] = 2;
    result_short[3] = -3;
    result_short[4] = 4;
    env->ReleaseShortArrayElements(jsarray, result_short, 0);
}

extern "C" JNIEXPORT void JNICALL Java_org_jetbrains_skiko_tests_TestHelpersKt__1nFillIntArrayOf5
(JNIEnv* env, jclass jclass, jintArray jiarray) {
    jint *result_int = env->GetIntArrayElements(jiarray, NULL);
    result_int[0] = 0;
    result_int[1] = 1;
    result_int[2] = -22;
    result_int[3] = 3;
    result_int[4] = 4;
    env->ReleaseIntArrayElements(jiarray, result_int, 0);
}

extern "C" JNIEXPORT void JNICALL Java_org_jetbrains_skiko_tests_TestHelpersKt__1nFillDoubleArrayOf5
(JNIEnv* env, jclass jclass, jdoubleArray jdarray) {
    jdouble *result_double = env->GetDoubleArrayElements(jdarray, NULL);
    result_double[0] = -0.001;
    result_double[1] = 0.00222;
    result_double[2] = 2.71828;
    result_double[3] = 3.1415;
    result_double[4] = 10000000.9991;
    env->ReleaseDoubleArrayElements(jdarray, result_double, 0);
}

static inline jlong ptrToJlong(void* ptr) {
    return static_cast<jlong>(reinterpret_cast<uintptr_t>(ptr));
}

extern "C" JNIEXPORT jlong JNICALL Java_org_jetbrains_skiko_tests_TestHelpersKt__1nStringByIndex
(JNIEnv* env, jclass jclass, jint index) {
    switch (index) {
        case 0: return ptrToJlong(new SkString("Hello"));
        case 1: return ptrToJlong(new SkString("Привет"));
        case 2: return ptrToJlong(new SkString("你好"));
        default: return 0;
    }
}

extern "C" JNIEXPORT jlong JNICALL Java_org_jetbrains_skiko_tests_TestHelpersKt__1nWriteArraysOfInts
(JNIEnv* env, jclass jclass, jobjectArray arrayOfIntArray) {
    // hardcoded length is ok for testing purposes
    jsize len = 3; //(*env)->GetArrayLength(env, arrayOfIntArray);

    int *mem = reinterpret_cast<int*>(malloc(3 * 4 * 4)); // 3 arrays. each array consists of 4 ints

    for (int i = 0; i < len; i++) {
        jintArray array = (jintArray) env->GetObjectArrayElement(arrayOfIntArray, i);
        jint *result_int = env->GetIntArrayElements(array, NULL);
        for (int j = 0; j < 4; j++) {
            mem[(i * 4) + j] = result_int[j];
        }
        env->ReleaseIntArrayElements(array, result_int, 0);
    }

    return reinterpret_cast<jlong>(mem);
}

#if defined(SK_GL) && defined(__linux__)
namespace {
struct TestGlContextJvm {
    Display* display;
    GLXWindow surface;
    GLXContext context;
    Window window;
};

static Bool waitForWindow(Display* dpy, XEvent* event, XPointer arg) {
    return (event->xmap.window == (Window)arg) && (event->type == MapNotify);
}

static void deleteTestGlContextJvm(TestGlContextJvm* instance) {
    if (instance == nullptr) return;
    glXMakeContextCurrent(instance->display, None, None, nullptr);
    glXDestroyWindow(instance->display, instance->surface);
    glXDestroyContext(instance->display, instance->context);
    XDestroyWindow(instance->display, instance->window);
    XCloseDisplay(instance->display);
    delete instance;
}
}

extern "C" JNIEXPORT jlong JNICALL Java_org_jetbrains_skiko_tests_TestHelpersKt_TestGlContext_1nCreate
(JNIEnv* env, jclass jclass) {
    const int glxContextAttribs[] {
        GLX_DRAWABLE_TYPE, GLX_WINDOW_BIT,
        GLX_RENDER_TYPE, GLX_RGBA_BIT,
        GLX_DOUBLEBUFFER, True,
        GLX_RED_SIZE, 8,
        GLX_GREEN_SIZE, 8,
        GLX_BLUE_SIZE, 8,
        None
    };

    Display* display = XOpenDisplay(nullptr);
    if (display == nullptr) {
        return 0;
    }

    int numConfigs = 0;
    GLXFBConfig* fbConfigs = glXChooseFBConfig(display, DefaultScreen(display), glxContextAttribs, &numConfigs);
    if (fbConfigs == nullptr || numConfigs == 0) {
        if (fbConfigs != nullptr) XFree(fbConfigs);
        XCloseDisplay(display);
        return 0;
    }
    GLXFBConfig fbConfig = fbConfigs[0];
    XFree(fbConfigs);

    XVisualInfo* visual = glXGetVisualFromFBConfig(display, fbConfig);
    if (visual == nullptr) {
        XCloseDisplay(display);
        return 0;
    }

    XSetWindowAttributes setWindowAttributes {};
    setWindowAttributes.event_mask = StructureNotifyMask;
    setWindowAttributes.border_pixel = 0;
    setWindowAttributes.colormap = XCreateColormap(display, RootWindow(display, visual->screen), visual->visual, AllocNone);
    const int setWindowAttributesMask = CWBorderPixel | CWColormap | CWEventMask;

    Window window = XCreateWindow(
        display,
        RootWindow(display, visual->screen),
        0,
        0,
        1280,
        720,
        0,
        visual->depth,
        InputOutput,
        visual->visual,
        setWindowAttributesMask,
        &setWindowAttributes
    );
    XFree(visual);

    GLXWindow surface = glXCreateWindow(display, fbConfig, window, nullptr);
    if (surface == 0) {
        XDestroyWindow(display, window);
        XCloseDisplay(display);
        return 0;
    }

    GLXContext context = glXCreateNewContext(display, fbConfig, GLX_RGBA_TYPE, nullptr, True);
    if (context == nullptr) {
        glXDestroyWindow(display, surface);
        XDestroyWindow(display, window);
        XCloseDisplay(display);
        return 0;
    }

    XMapWindow(display, window);
    XEvent event;
    XIfEvent(display, &event, waitForWindow, (XPointer)window);

    return ptrToJlong(new TestGlContextJvm { display, surface, context, window });
}

extern "C" JNIEXPORT jlong JNICALL Java_org_jetbrains_skiko_tests_TestHelpersKt_TestGlContext_1nGetFinalizer
(JNIEnv* env, jclass jclass) {
    return ptrToJlong(reinterpret_cast<void*>(deleteTestGlContextJvm));
}

extern "C" JNIEXPORT void JNICALL Java_org_jetbrains_skiko_tests_TestHelpersKt_TestGlContext_1nMakeCurrent
(JNIEnv* env, jclass jclass, jlong ptr) {
    auto* instance = reinterpret_cast<TestGlContextJvm*>(static_cast<uintptr_t>(ptr));
    if (instance != nullptr) {
        glXMakeContextCurrent(instance->display, instance->surface, instance->surface, instance->context);
    }
}

extern "C" JNIEXPORT void JNICALL Java_org_jetbrains_skiko_tests_TestHelpersKt_TestGlContext_1nSwapBuffers
(JNIEnv* env, jclass jclass, jlong ptr) {
    auto* instance = reinterpret_cast<TestGlContextJvm*>(static_cast<uintptr_t>(ptr));
    if (instance != nullptr) {
        glXSwapBuffers(instance->display, instance->surface);
    }
}
#else
extern "C" JNIEXPORT jlong JNICALL Java_org_jetbrains_skiko_tests_TestHelpersKt_TestGlContext_1nCreate
(JNIEnv* env, jclass jclass) {
    return 0;
}

extern "C" JNIEXPORT jlong JNICALL Java_org_jetbrains_skiko_tests_TestHelpersKt_TestGlContext_1nGetFinalizer
(JNIEnv* env, jclass jclass) {
    return 0;
}

extern "C" JNIEXPORT void JNICALL Java_org_jetbrains_skiko_tests_TestHelpersKt_TestGlContext_1nMakeCurrent
(JNIEnv* env, jclass jclass, jlong ptr) {}

extern "C" JNIEXPORT void JNICALL Java_org_jetbrains_skiko_tests_TestHelpersKt_TestGlContext_1nSwapBuffers
(JNIEnv* env, jclass jclass, jlong ptr) {}
#endif
