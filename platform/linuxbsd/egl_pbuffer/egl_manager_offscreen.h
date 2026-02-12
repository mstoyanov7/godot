
// MIT License
#pragma once
#ifdef GLES3_ENABLED
#include "drivers/egl/egl_manager.h"
#include "servers/display_server.h" // DisplayServer::WindowID
// Use Godot's GLAD headers (no system EGL headers here).
#include "thirdparty/glad/glad/egl.h"
#include "thirdparty/glad/glad/gl.h"

#include <atomic>
#include <cstdint>
#include <cstring>

#ifndef GL_OES_EGL_image
// Define the opaque image type if not present.
typedef void *GLeglImageOES;
#endif

// --- OES function pointer typedefs (avoid APIENTRYP to prevent macro dependency) ---
typedef void (*PFNGLEGLIMAGETARGETTEXTURE2DOESPROC)(GLenum target, GLeglImageOES image);
typedef void (*PFNGLEGLIMAGETARGETRENDERBUFFERSTORAGEOESPROC)(GLenum target, GLeglImageOES image);

// --- DMA-BUF export + native fence sync ---
typedef EGLBoolean (*PFNEGLEXPORTDMABUFIMAGEQUERYMESAPROC)(
    EGLDisplay dpy, EGLImageKHR image, int *fourcc, EGLint *num_planes, EGLuint64KHR *modifiers);
typedef EGLBoolean (*PFNEGLEXPORTDMABUFIMAGEMESAPROC)(
    EGLDisplay dpy, EGLImageKHR image, int *fds, EGLint *strides, EGLint *offsets);
typedef EGLint (*PFNEGLDUPNATIVEFENCEFDANDROIDPROC)(EGLDisplay dpy, EGLSyncKHR sync);

// KHR sync function pointer typedefs (resolved at runtime)
typedef EGLSyncKHR (*PFNEGLCREATESYNCKHRPROC)(EGLDisplay dpy, EGLenum type, const EGLint *attrib_list);
typedef EGLBoolean (*PFNEGLWAITSYNCKHRPROC)(EGLDisplay dpy, EGLSyncKHR sync, EGLint flags);
typedef EGLBoolean (*PFNEGLDESTROYSYNCKHRPROC)(EGLDisplay dpy, EGLSyncKHR sync);
#ifndef EGL_GL_TEXTURE_2D_KHR
#  define EGL_GL_TEXTURE_2D_KHR EGL_GL_TEXTURE_2D
#endif
#ifndef EGL_GL_RENDERBUFFER_KHR
#  define EGL_GL_RENDERBUFFER_KHR EGL_GL_RENDERBUFFER
#endif

// --- Android native fence sync tokens (define if headers don't provide) ---
#ifndef EGL_SYNC_NATIVE_FENCE_ANDROID
#define EGL_SYNC_NATIVE_FENCE_ANDROID 0x3144
#endif
#ifndef EGL_SYNC_NATIVE_FENCE_FD_ANDROID
#define EGL_SYNC_NATIVE_FENCE_FD_ANDROID 0x3145
#endif
#ifndef EGL_NO_NATIVE_FENCE_FD_ANDROID
#define EGL_NO_NATIVE_FENCE_FD_ANDROID -1
#endif
#ifndef EGL_NO_SYNC_KHR
#define EGL_NO_SYNC_KHR EGL_NO_SYNC
#endif

class EGLManagerOffscreen : public EGLManager {
private:
    // --- EGL objects (pbuffer-based) ---
    EGLDisplay egl_display = EGL_NO_DISPLAY;
    EGLConfig  egl_config  = nullptr;
    EGLContext egl_context = EGL_NO_CONTEXT;
    EGLSurface egl_surface = EGL_NO_SURFACE; // Pbuffer or NO_SURFACE for surfaceless
    // Runtime state
    bool use_gles = true;  // default GLES path
    bool vsync    = false; // offscreen: no-op
    bool has_surfaceless = false; // EGL_KHR_surfaceless_context availability
    int pbuf_w = 1;
    int pbuf_h = 1;
    // FBO + attachments used for rendering
    GLuint fbo = 0;
    GLuint color_tex = 0;     // when as_texture=true (attachment used for resolve/external images)
    GLuint color_rb = 0;      // when as_texture=false
    // Optional single-sample depth-stencil for non-MSAA rendering
    GLuint ss_depthstencil_rb = 0; // GL_DEPTH24_STENCIL8
    // MSAA path
    GLuint msaa_fbo = 0; // multisampled FBO for rendering
    GLuint msaa_color_rb = 0; // multisampled color renderbuffer
    GLuint msaa_depthstencil_rb = 0; // multisampled depth-stencil renderbuffer
    int msaa_samples = 0; // requested: 0,2,4,8,16
    int msaa_samples_applied = 0; // clamped to GL_MAX_SAMPLES
    bool enable_depth = false; // create depth-stencil attachments
    // EGLImage currently bound to resolve FBO
    EGLImage active_image = EGL_NO_IMAGE;
    bool using_external = false;
    // Internal resources
    EGLImage internal_image = EGL_NO_IMAGE;
    GLuint internal_tex = 0;
    GLuint internal_rb = 0;
    // Proc pointers resolved at runtime
    PFNEGLCREATEIMAGEPROC  pfn_eglCreateImage  = nullptr;
    PFNEGLDESTROYIMAGEPROC pfn_eglDestroyImage = nullptr;
    PFNGLEGLIMAGETARGETTEXTURE2DOESPROC          pfn_glEGLImageTargetTexture2DOES = nullptr;
    PFNGLEGLIMAGETARGETRENDERBUFFERSTORAGEOESPROC pfn_glEGLImageTargetRenderbufferStorageOES = nullptr;
    // --- MESA export + ANDROID fence ---
    PFNEGLEXPORTDMABUFIMAGEQUERYMESAPROC pfn_eglExportDMABUFImageQueryMESA = nullptr;
    PFNEGLEXPORTDMABUFIMAGEMESAPROC pfn_eglExportDMABUFImageMESA = nullptr;
    PFNEGLDUPNATIVEFENCEFDANDROIDPROC pfn_eglDupNativeFenceFDANDROID = nullptr;
    PFNEGLCREATESYNCKHRPROC pfn_eglCreateSyncKHR = nullptr;
    PFNEGLWAITSYNCKHRPROC pfn_eglWaitSyncKHR = nullptr;
    PFNEGLDESTROYSYNCKHRPROC pfn_eglDestroySyncKHR = nullptr;
    // Capabilities
    bool has_native_fence_ext = false; // detected via eglQueryString
    bool has_dmabuf_export_ext = false;   // eglQueryString
public:
    // NOTE: The base class' public methods are not virtual in Godot; do not mark as override.
    Error initialize(void *p_native_display, EGLenum p_renderer);
    Error open_display(void *p_native_display); // no-op
    Error window_create(DisplayServer::WindowID p_window_id,
                        void *p_native_display,
                        void *p_native_window,
                        int p_width, int p_height);
    void  window_destroy(DisplayServer::WindowID p_window_id);
    void  window_make_current(DisplayServer::WindowID p_window_id);
    void  set_use_vsync(bool p_use) { vsync = false; }
    bool  is_using_vsync() const { return false; }
    void  swap_buffers();
    void  release_current();
    EGLContext get_context(DisplayServer::WindowID p_window_id) { return egl_context; }
    // --- MSAA / Depth configuration ---
    void set_msaa_samples(int samples);           // {0,2,4,8,16}
    int  get_msaa_samples() const { return msaa_samples; }
    void set_enable_depth(bool enable);
    bool get_enable_depth() const { return enable_depth; }
    // Helpers for users of the offscreen path
    bool ensure_internal_render_target(int width, int height, bool as_texture);
    bool set_external_render_target(EGLImage image, int width, int height, bool as_texture);
    bool clear_external_render_target();
    EGLImage get_current_egl_image() const { return active_image; }
    // Convenience: bind the correct draw FBO (MSAA if enabled, else resolve FBO)
    void bind_draw_fbo() const;
    GLuint get_draw_fbo() const { return (msaa_samples_applied > 0) ? msaa_fbo : fbo; }
    bool supports_native_fence_sync() const { return has_native_fence_ext; }
protected:
    // The base class will call these; keep them simple and avoid platform-specific constants here.
    virtual const char *_get_platform_extension_name() const override { return "EGL_EXT_platform_base"; }
    virtual EGLenum _get_platform_extension_enum() const override { return 0; }
    virtual EGLenum _get_platform_api_enum() const override { return use_gles ? EGL_OPENGL_ES_API : EGL_OPENGL_API; }
    virtual Vector<EGLAttrib> _get_platform_display_attributes() const override { return Vector<EGLAttrib>(); }
    virtual Vector<EGLint> _get_platform_context_attribs() const override;
private:
    bool _choose_config(EGLenum p_renderer, EGLint p_surface_type);
    bool _create_context(EGLenum p_renderer);
    bool _create_pbuffer(int w, int h);
    void _resolve_procs();
    // Render-target management
    void _unbind_and_destroy_fbo();
    void _destroy_internal_image();
    bool _bind_image_to_fbo(EGLImage image, bool as_texture, int width, int height);
    bool _create_internal_image_gl_objects(int width, int height, bool as_texture);
    // MSAA/Depth helpers
    void _destroy_msaa_and_depth();
    bool _create_msaa_and_depth(int width, int height);
    void _ensure_ss_depth_for_resolve_fbo(int width, int height);
    void _resolve_msaa_if_needed();
    int _clamp_msaa_to_supported(int req_samples) const;
    void _detect_capabilities();
};
#endif // GLES3_ENABLED
