#ifdef GLES3_ENABLED
#include "platform/linuxbsd/egl_pbuffer/egl_manager_offscreen.h"
#include <cstdlib>
#include <algorithm>
#include <unistd.h>

static void *get_env_ptr(const char *name) {
	const char *value = std::getenv(name);
	if (!value || !*value) {
		return nullptr;
	}
	char *end = nullptr;
	unsigned long long parsed = std::strtoull(value, &end, 0);
	if (end == value) {
		return nullptr;
	}
	return reinterpret_cast<void *>(static_cast<uintptr_t>(parsed));
}

// ---------------------------------------------------------
// Context attributes
// ---------------------------------------------------------
Vector<EGLint> EGLManagerOffscreen::_get_platform_context_attribs() const {
    Vector<EGLint> a;
#if defined(OPENGL_ENABLED)
    a.push_back(EGL_CONTEXT_MAJOR_VERSION); a.push_back(3);
    a.push_back(EGL_CONTEXT_MINOR_VERSION); a.push_back(3);
#else
    a.push_back(EGL_CONTEXT_CLIENT_VERSION); a.push_back(3);
#endif
    a.push_back(EGL_NONE);
    return a;
}

// ---------------------------------------------------------
// Resolve EGL/GL image procs (and dma-buf export / fence)
// ---------------------------------------------------------
void EGLManagerOffscreen::_resolve_procs() {
    if (!pfn_eglCreateImage) {
        pfn_eglCreateImage = (PFNEGLCREATEIMAGEPROC)eglGetProcAddress("eglCreateImage");
        if (!pfn_eglCreateImage)
            pfn_eglCreateImage = (PFNEGLCREATEIMAGEPROC)eglGetProcAddress("eglCreateImageKHR");
    }
    if (!pfn_eglDestroyImage) {
        pfn_eglDestroyImage = (PFNEGLDESTROYIMAGEPROC)eglGetProcAddress("eglDestroyImage");
        if (!pfn_eglDestroyImage)
            pfn_eglDestroyImage = (PFNEGLDESTROYIMAGEPROC)eglGetProcAddress("eglDestroyImageKHR");
    }
    if (!pfn_glEGLImageTargetTexture2DOES)
        pfn_glEGLImageTargetTexture2DOES = (PFNGLEGLIMAGETARGETTEXTURE2DOESPROC)eglGetProcAddress("glEGLImageTargetTexture2DOES");
    if (!pfn_glEGLImageTargetRenderbufferStorageOES)
        pfn_glEGLImageTargetRenderbufferStorageOES = (PFNGLEGLIMAGETARGETRENDERBUFFERSTORAGEOESPROC)eglGetProcAddress("glEGLImageTargetRenderbufferStorageOES");

}

bool EGLManagerOffscreen::_choose_config(EGLenum p_renderer, EGLint p_surface_type) {
    EGLint attrs[] = {
		EGL_SURFACE_TYPE,    p_surface_type,
    	EGL_RENDERABLE_TYPE, p_renderer == EGL_OPENGL_API ? EGL_OPENGL_BIT : EGL_OPENGL_ES3_BIT,
    	EGL_RED_SIZE,        8, 
		EGL_GREEN_SIZE, 	 8, 
		EGL_BLUE_SIZE, 		 8,
    	EGL_ALPHA_SIZE,      8,
    	EGL_DEPTH_SIZE,      24,
    	EGL_NONE
    };
    EGLint num = 0;
    if (!eglChooseConfig(egl_display, attrs, &egl_config, 1, &num) || num < 1) {
		OS::get_singleton()->print("eglChooseConfig failed\n");
        return false;
    }
    return true;
}

bool EGLManagerOffscreen::_create_context(EGLenum p_renderer) {
    use_gles = p_renderer == EGL_OPENGL_API ? false : true;
    if (!eglBindAPI(p_renderer)) {
        return false;
    }
    Vector<EGLint> ctx = _get_platform_context_attribs();
    EGLContext share = EGL_NO_CONTEXT;
	void *external_share_context = get_env_ptr("GODOT_EGL_SHARE_CONTEXT_PTR");
	if (external_share_context) {
		share = reinterpret_cast<EGLContext>(external_share_context);
		OS::get_singleton()->print("Shared context used from env(GODOT_EGL_SHARE_CONTEXT_PTR)\n");
	}
    egl_context = eglCreateContext(egl_display, egl_config, share, ctx.ptrw());
    return (egl_context != EGL_NO_CONTEXT);
}

bool EGLManagerOffscreen::_create_pbuffer(int w, int h) {
    OS::get_singleton()->print("_create_pbuffer(%d,%d)\n", w, h);
    const EGLint pbuf_attrs[] = { EGL_WIDTH, w, EGL_HEIGHT, h, EGL_NONE };
    egl_surface = eglCreatePbufferSurface(egl_display, egl_config, pbuf_attrs);
    if (egl_surface == EGL_NO_SURFACE) {
        return false;
    }
    pbuf_w = w;
    pbuf_h = h;
    return true;
}

void EGLManagerOffscreen::_detect_capabilities() {
    const char *exts = eglQueryString(egl_display, EGL_EXTENSIONS);
    has_native_fence_ext = false;
    has_dmabuf_export_ext = false;
    has_surfaceless = false;
    if (exts) {
        if (std::strstr(exts, "EGL_ANDROID_native_fence_sync")) {
            _resolve_procs();
            has_native_fence_ext = (pfn_eglCreateSyncKHR && pfn_eglWaitSyncKHR && pfn_eglDestroySyncKHR && pfn_eglDupNativeFenceFDANDROID);
        }
        if (std::strstr(exts, "EGL_MESA_image_dma_buf_export")) {
            _resolve_procs();
            has_dmabuf_export_ext = (pfn_eglExportDMABUFImageQueryMESA && pfn_eglExportDMABUFImageMESA);
        }
        if (std::strstr(exts, "EGL_KHR_surfaceless_context")) {
            has_surfaceless = true;
        }
    }
	OS::get_singleton()->print("EGLManagerOffscreen (has_native_fence_ext=%d, has_dmabuf_export_ext=%d, has_surfaceless=%d)\n", has_native_fence_ext, has_dmabuf_export_ext, has_surfaceless);
}
Error EGLManagerOffscreen::initialize(void *p_native_display, EGLenum p_renderer) {
#if defined(GLAD_ENABLED) && !defined(EGL_STATIC)
	// Loading EGL with a new display gets us just the bare minimum API. We'll then
	// have to temporarily get a proper display and reload EGL once again to
	// initialize everything else.
	if (!gladLoaderLoadEGL(EGL_NO_DISPLAY)) {
		ERR_FAIL_V_MSG(ERR_UNAVAILABLE, "Can't load EGL.");
	}
#endif
	EGLint fl_surface_type = EGL_PBUFFER_BIT;
	void *external_egl_display = get_env_ptr("GODOT_EGL_DISPLAY_PTR");
	if (external_egl_display) {
		egl_display = reinterpret_cast<EGLDisplay>(external_egl_display);
	}
    if (egl_display == EGL_NO_DISPLAY) {
		// Prefer surfaceless if available; otherwise use default display.
#ifdef EGL_PLATFORM_SURFACELESS_MESA
      	egl_display = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
		//egl_display = eglGetPlatformDisplay(EGL_PLATFORM_X11_KHR, nullptr, nullptr);
#endif
        if (egl_display == EGL_NO_DISPLAY) {
            egl_display = eglGetDisplay(p_native_display);
        }
    }else{
		OS::get_singleton()->print("External display set from env(GODOT_EGL_DISPLAY_PTR)\n");
		fl_surface_type = EGL_WINDOW_BIT;
	}
    if (egl_display == EGL_NO_DISPLAY) {
		return ERR_CANT_CREATE;
	}
    if (!eglInitialize(egl_display, nullptr, nullptr)) {
		return ERR_CANT_CREATE;
	}
#if defined(GLAD_ENABLED) && !defined(EGL_STATIC)
	// Loading EGL with a new display gets us just the bare minimum API. We'll then
	// have to temporarily get a proper display and reload EGL once again to
	// initialize everything else.
	if (!gladLoaderLoadEGL(egl_display)) {
		ERR_FAIL_V_MSG(ERR_UNAVAILABLE, "Can't load EGL.");
	}
#endif		
    if (!_choose_config(p_renderer, fl_surface_type)) {
		return ERR_CANT_CREATE;
	}
    if (!_create_context(p_renderer)) {
		return ERR_CANT_CREATE;
	}

    // Detect extension capabilities up-front
    _detect_capabilities();

    return OK;
}

Error EGLManagerOffscreen::open_display(void *p_native_display) { 
	return OK; 
}

Error EGLManagerOffscreen::window_create(DisplayServer::WindowID p_window_id,
                                         void *p_native_display,
                                         void *p_native_window,
                                         int p_width, int p_height) {
    // Surfaceless path if supported; fallback to a tiny pbuffer otherwise
    if (has_surfaceless) {
        if (!eglMakeCurrent(egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, egl_context)) {
            return ERR_CANT_CREATE;
        }
    } else {
        if (egl_surface == EGL_NO_SURFACE) {
            if (!_create_pbuffer(p_width > 0 ? p_width : 1, p_height > 0 ? p_height : 1)) {
                return ERR_CANT_CREATE;
            }
        }
        if (!eglMakeCurrent(egl_display, egl_surface, egl_surface, egl_context)) {
            return ERR_CANT_CREATE;
        }
    }
    _resolve_procs(); // load function pointers

    // Create an internal EGLImage-backed resolve target (texture)
    if (!ensure_internal_render_target(p_width > 0 ? p_width : 1, p_height > 0 ? p_height : 1, /*as_texture=*/true))
        return ERR_CANT_CREATE;
#if 0
    // Decide output path (AUTO/FORCE_* settings)
    _decide_output_mode_once();
#endif
    return OK;
}

void EGLManagerOffscreen::_unbind_and_destroy_fbo() {
    if (fbo)       { glBindFramebuffer(GL_FRAMEBUFFER, 0); glDeleteFramebuffers(1, &fbo); fbo = 0; }
    if (color_tex) { glDeleteTextures(1, &color_tex); color_tex = 0; }
    if (color_rb)  { glDeleteRenderbuffers(1, &color_rb); color_rb = 0; }
    if (ss_depthstencil_rb) { glDeleteRenderbuffers(1, &ss_depthstencil_rb); ss_depthstencil_rb = 0; }
    _destroy_msaa_and_depth();
}

void EGLManagerOffscreen::_destroy_internal_image() {
    if (internal_image && pfn_eglDestroyImage) { pfn_eglDestroyImage(egl_display, internal_image); }
    internal_image = EGL_NO_IMAGE;
    if (internal_tex) { glDeleteTextures(1, &internal_tex); internal_tex = 0; }
    if (internal_rb)  { glDeleteRenderbuffers(1, &internal_rb); internal_rb = 0; }
}

void EGLManagerOffscreen::window_destroy(DisplayServer::WindowID p_window_id) {
    _unbind_and_destroy_fbo();
    _destroy_internal_image();
    active_image   = EGL_NO_IMAGE;
    using_external = false;
    if (egl_surface != EGL_NO_SURFACE) { eglDestroySurface(egl_display, egl_surface); egl_surface = EGL_NO_SURFACE; }
    if (egl_context != EGL_NO_CONTEXT) { eglDestroyContext(egl_display, egl_context); egl_context = EGL_NO_CONTEXT; }
    if (egl_display != EGL_NO_DISPLAY) { eglTerminate(egl_display); egl_display = EGL_NO_DISPLAY; }
}

void EGLManagerOffscreen::window_make_current(DisplayServer::WindowID p_window_id) {
    //if (egl_display && egl_surface && egl_context)
    if (has_surfaceless) eglMakeCurrent(egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, egl_context);
    else eglMakeCurrent(egl_display, egl_surface, egl_surface, egl_context);
}

void EGLManagerOffscreen::swap_buffers() {
    if (egl_display != EGL_NO_DISPLAY && egl_surface != EGL_NO_SURFACE) {
        eglSwapBuffers(egl_display, egl_surface);
    }
}

void EGLManagerOffscreen::release_current() {
    eglMakeCurrent(egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
}

bool EGLManagerOffscreen::_bind_image_to_fbo(EGLImage image, bool as_texture, int width, int height) {
    if (image == EGL_NO_IMAGE) return false;
    if (!pfn_glEGLImageTargetTexture2DOES || !pfn_glEGLImageTargetRenderbufferStorageOES) return false;

    _unbind_and_destroy_fbo();
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);

    if (as_texture) {
        // Reuse internal_tex when binding our own internal_image; avoid duplicate texture objects.
        GLuint attach_tex = 0;
        if (image == internal_image && internal_tex != 0) {
            attach_tex = internal_tex;
        } else {
            glGenTextures(1, &color_tex);
            attach_tex = color_tex;
        }

        glBindTexture(GL_TEXTURE_2D, attach_tex);
        pfn_glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, (GLeglImageOES)image);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, attach_tex, 0);
    } else {
        glGenRenderbuffers(1, &color_rb);
        glBindRenderbuffer(GL_RENDERBUFFER, color_rb);
        pfn_glEGLImageTargetRenderbufferStorageOES(GL_RENDERBUFFER, (GLeglImageOES)image);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color_rb);
    }

    // If depth requested and MSAA disabled, attach single-sample depth-stencil to resolve FBO
    if (enable_depth && msaa_samples == 0) {
        _ensure_ss_depth_for_resolve_fbo(width, height);
    }

    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    pbuf_w = width; 
	pbuf_h = height;
    active_image = image;

    // If MSAA requested (>0), build MSAA FBO with color + depth-stencil
    if (msaa_samples > 0) {
        if (!_create_msaa_and_depth(width, height)) {
            OS::get_singleton()->printerr("MSAA/Depth FBO creation failed, falling back to single-sample.\n");
            _destroy_msaa_and_depth();
            msaa_samples_applied = 0;
        }
    }
    OS::get_singleton()->print("_bind_image_to_fbo width %d height %d\n", pbuf_w, pbuf_h);
    return (status == GL_FRAMEBUFFER_COMPLETE);
}

bool EGLManagerOffscreen::_create_internal_image_gl_objects(int width, int height, bool as_texture) {
    if (as_texture) {
        if (!internal_tex) { glGenTextures(1, &internal_tex); }
        glBindTexture(GL_TEXTURE_2D, internal_tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    } else {
        if (!internal_rb) { glGenRenderbuffers(1, &internal_rb); }
        glBindRenderbuffer(GL_RENDERBUFFER, internal_rb);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, width, height);
    }
    return true;
}

bool EGLManagerOffscreen::ensure_internal_render_target(int width, int height, bool as_texture) {
    if (!pfn_eglCreateImage) _resolve_procs();
    if (!pfn_eglCreateImage) return false;
    window_make_current(0);
    using_external = false;
    _unbind_and_destroy_fbo();
    _destroy_internal_image();
    if (!_create_internal_image_gl_objects(width, height, as_texture)) return false;

    // Attribute list can be nullptr; default preserved = FALSE per spec.
    if (as_texture) {
        internal_image = pfn_eglCreateImage(egl_display, egl_context,
                                            EGL_GL_TEXTURE_2D_KHR,
                                            (EGLClientBuffer)(uintptr_t)internal_tex,
                                            nullptr);
    } else {
        internal_image = pfn_eglCreateImage(egl_display, egl_context,
                                            EGL_GL_RENDERBUFFER_KHR,
                                            (EGLClientBuffer)(uintptr_t)internal_rb,
                                            nullptr);
    }
    if (internal_image == EGL_NO_IMAGE) return false;
    bool ok = _bind_image_to_fbo(internal_image, as_texture, width, height);
    return ok;
}

bool EGLManagerOffscreen::set_external_render_target(EGLImage image, int width, int height, bool as_texture) {
    if (image == EGL_NO_IMAGE) return false;
    window_make_current(0);
    bool ok = _bind_image_to_fbo(image, as_texture, width, height);
    using_external = ok;
    return ok;
}

bool EGLManagerOffscreen::clear_external_render_target() {
    if (!using_external) return true;
    using_external = false;
    if (internal_image == EGL_NO_IMAGE) return false;
    bool as_texture = (internal_tex != 0);
    return _bind_image_to_fbo(internal_image, as_texture, pbuf_w, pbuf_h);
}

// ---------------------------------------------------------
// MSAA / Depth helpers
// ---------------------------------------------------------
int EGLManagerOffscreen::_clamp_msaa_to_supported(int req_samples) const {
    if (req_samples <= 0) return 0;
    GLint max_samples = 0;
    glGetIntegerv(GL_MAX_SAMPLES, &max_samples);
    int candidates[5] = {2,4,8,16,0};
    int chosen = 0;
    for (int i = 0; i < 4; ++i) {
        if (req_samples >= candidates[i] && candidates[i] <= max_samples) chosen = candidates[i];
    }
    return chosen; // 0 if none supported
}

void EGLManagerOffscreen::_destroy_msaa_and_depth() {
    if (msaa_depthstencil_rb) { glDeleteRenderbuffers(1, &msaa_depthstencil_rb); msaa_depthstencil_rb = 0; }
    if (msaa_color_rb) { glDeleteRenderbuffers(1, &msaa_color_rb); msaa_color_rb = 0; }
    if (msaa_fbo) { glDeleteFramebuffers(1, &msaa_fbo); msaa_fbo = 0; }
    msaa_samples_applied = 0;
}

bool EGLManagerOffscreen::_create_msaa_and_depth(int width, int height) {
    // Compute applied samples (clamped to GL_MAX_SAMPLES)
    msaa_samples_applied = _clamp_msaa_to_supported(msaa_samples);
    if (msaa_samples_applied <= 0 && !enable_depth) {
        return true; // nothing to do
    }

    // Create MSAA FBO (even if depth-only requested, we still render to resolve FBO directly)
    if (msaa_samples_applied > 0) {
        glGenFramebuffers(1, &msaa_fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, msaa_fbo);

        glGenRenderbuffers(1, &msaa_color_rb);
        glBindRenderbuffer(GL_RENDERBUFFER, msaa_color_rb);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, msaa_samples_applied, GL_RGBA8, width, height);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, msaa_color_rb);

        if (enable_depth) {
            glGenRenderbuffers(1, &msaa_depthstencil_rb);
            glBindRenderbuffer(GL_RENDERBUFFER, msaa_depthstencil_rb);
            glRenderbufferStorageMultisample(GL_RENDERBUFFER, msaa_samples_applied, GL_DEPTH24_STENCIL8, width, height);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, msaa_depthstencil_rb);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, msaa_depthstencil_rb);
        }

        GLenum s = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        if (s != GL_FRAMEBUFFER_COMPLETE) return false;
    } else {
        // No MSAA, but depth requested -> attach single-sample depth to resolve FBO
        if (enable_depth) {
            _ensure_ss_depth_for_resolve_fbo(width, height);
        }
    }
    return true;
}

void EGLManagerOffscreen::_ensure_ss_depth_for_resolve_fbo(int width, int height) {
    if (!enable_depth) return;
    if (msaa_samples > 0) return; // handled by MSAA depth
    if (!fbo) return;

    if (!ss_depthstencil_rb) glGenRenderbuffers(1, &ss_depthstencil_rb);
    glBindRenderbuffer(GL_RENDERBUFFER, ss_depthstencil_rb);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, ss_depthstencil_rb);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, ss_depthstencil_rb);
}

void EGLManagerOffscreen::_resolve_msaa_if_needed() {
    if (msaa_samples_applied <= 0) return;
    if (!msaa_fbo || !fbo) return;

    glBindFramebuffer(GL_READ_FRAMEBUFFER, msaa_fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
    glBlitFramebuffer(0, 0, pbuf_w, pbuf_h,
                      0, 0, pbuf_w, pbuf_h,
                      GL_COLOR_BUFFER_BIT, GL_LINEAR);
}
void EGLManagerOffscreen::set_msaa_samples(int samples) {
    msaa_samples = samples;
}
void EGLManagerOffscreen::set_enable_depth(bool enable) {
    enable_depth = enable;
}
void EGLManagerOffscreen::bind_draw_fbo() const {
    glBindFramebuffer(GL_FRAMEBUFFER, get_draw_fbo());
}
#endif
