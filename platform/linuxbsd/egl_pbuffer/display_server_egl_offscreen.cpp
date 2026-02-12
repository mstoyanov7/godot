/**************************************************************************/
/*  display_server_egl_offscreen.cpp                                      */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "display_server_egl_offscreen.h"
#include "core/config/project_settings.h"
#include "core/io/file_access_pack.h"

Ref<RenderingNativeSurface> DisplayServerEGLOffscreen::native_surface = nullptr;

DisplayServerEGLOffscreen *DisplayServerEGLOffscreen::get_singleton() {
	return (DisplayServerEGLOffscreen *)DisplayServer::get_singleton();
}

void DisplayServerEGLOffscreen::set_native_surface(Ref<RenderingNativeSurface> p_native_surface) {
	native_surface = p_native_surface;
}

void DisplayServerEGLOffscreen::_bind_methods() {
	ClassDB::bind_static_method("DisplayServerEGLOffscreen", D_METHOD("set_native_surface", "native_surface"), &DisplayServerEGLOffscreen::set_native_surface);
	ClassDB::bind_method(D_METHOD("resize_window", "size", "id"), &DisplayServerEGLOffscreen::resize_window);
	ClassDB::bind_method(D_METHOD("set_content_scale", "content_scale"), &DisplayServerEGLOffscreen::set_content_scale);
	ClassDB::bind_method(D_METHOD("touch_press", "idx", "x", "y", "pressed", "double_click", "window"), &DisplayServerEGLOffscreen::touch_press);
	ClassDB::bind_method(D_METHOD("touch_drag", "idx", "prev_x", "prev_y", "x", "y", "pressure", "tilt", "window"), &DisplayServerEGLOffscreen::touch_drag);
	ClassDB::bind_method(D_METHOD("touches_canceled", "idx", "window"), &DisplayServerEGLOffscreen::touches_canceled);
	ClassDB::bind_method(D_METHOD("key", "key", "char", "unshifted", "physical", "modifiers", "pressed", "window"), &DisplayServerEGLOffscreen::key, DEFVAL(MAIN_WINDOW_ID));
	ClassDB::bind_method(D_METHOD("mouse_button", "x", "y", "button", "pressed", "button_mask", "window"), &DisplayServerEGLOffscreen::mouse_button, DEFVAL(MAIN_WINDOW_ID));
	ClassDB::bind_method(D_METHOD("mouse_motion", "x", "y", "rel_x", "rel_y", "button_mask", "window"), &DisplayServerEGLOffscreen::mouse_motion, DEFVAL(MAIN_WINDOW_ID));
}

DisplayServerEGLOffscreen::DisplayServerEGLOffscreen(const String &p_rendering_driver, WindowMode p_mode, DisplayServer::VSyncMode p_vsync_mode, uint32_t p_flags, const Vector2i *p_position, const Vector2i &p_resolution, int p_screen, Context p_context, Error &r_error) {
#ifdef GLES3_ENABLED
#ifdef SOWRAP_ENABLED
#ifdef DEBUG_ENABLED
	int dylibloader_verbose = 1;
#else
	int dylibloader_verbose = 0;
#endif // DEBUG_ENABLED
#endif // SOWRAP_ENABLED
#endif // GLES3_ENABLED
	rendering_driver = p_rendering_driver;
	context = p_context;
	native_menu = memnew(NativeMenu);
	Input::get_singleton()->set_event_dispatch_function(_dispatch_input_events);

	#ifdef GLES3_ENABLED
	if (rendering_driver == "opengl3" || rendering_driver == "opengl3_es") {
		if (rendering_driver == "opengl3") {
			egl_manager = memnew(EGLManagerOffscreen);
			if (egl_manager->initialize(EGL_DEFAULT_DISPLAY, EGL_OPENGL_API) != OK) {
				memdelete(egl_manager);
				egl_manager = nullptr;
				bool fallback = GLOBAL_GET("rendering/gl_compatibility/fallback_to_gles");
				if (fallback) {
					WARN_PRINT("Your video card drivers seem not to support the required OpenGL version, switching to OpenGLES.");
					rendering_driver = "opengl3_es";
				} else {
					r_error = ERR_UNAVAILABLE;
					ERR_FAIL_MSG("Could not initialize OpenGL.");
				}
			} else {
				RasterizerGLES3::make_current(true);
			}
		}
		if (rendering_driver == "opengl3_es") {
			egl_manager = memnew(EGLManagerOffscreen);
			if (egl_manager->initialize(EGL_DEFAULT_DISPLAY, EGL_OPENGL_ES_API) != OK) {
				memdelete(egl_manager);
				egl_manager = nullptr;
				r_error = ERR_CANT_CREATE;
				ERR_FAIL_MSG("Could not initialize GLES3.");
			}
			RasterizerGLES3::make_current(false);
		}

		WindowData &wd = main_window;
		wd.id = -1;
		wd.rect.size = p_resolution;
		if(egl_manager != nullptr){
			egl_manager->window_make_current(MAIN_WINDOW_ID);
		}
	}
#endif // GLES3_ENABLED	
	r_error = OK;
}

DisplayServerEGLOffscreen::~DisplayServerEGLOffscreen() {
	if (native_menu) {
		memdelete(native_menu);
		native_menu = nullptr;
	}
#ifdef GLES3_ENABLED
	if (egl_manager) {
		egl_manager->window_destroy(MAIN_WINDOW_ID);
	}
#endif
}

DisplayServer *DisplayServerEGLOffscreen::create_func(const String &p_rendering_driver, WindowMode p_mode, DisplayServer::VSyncMode p_vsync_mode, uint32_t p_flags, const Vector2i *p_position, const Vector2i &p_resolution, int p_screen, Context p_context, Error &r_error) {
	return memnew(DisplayServerEGLOffscreen(p_rendering_driver, p_mode, p_vsync_mode, p_flags, p_position, p_resolution, p_screen, p_context, r_error));
}

Vector<String> DisplayServerEGLOffscreen::get_rendering_drivers_func() {
	Vector<String> drivers;

	#if defined(GLES3_ENABLED)
		drivers.push_back("opengl3");
		drivers.push_back("opengl3_es");
	#endif

	return drivers;
}

void DisplayServerEGLOffscreen::register_egloffscreen_driver() {
	register_create_function("egloffscreen", DisplayServerEGLOffscreen::create_func, DisplayServerEGLOffscreen::get_rendering_drivers_func);
}

// MARK: Events

void DisplayServerEGLOffscreen::window_set_rect_changed_callback(const Callable &p_callable, WindowID p_window) {
	window_resize_callbacks[p_window] = p_callable;
}

void DisplayServerEGLOffscreen::window_set_window_event_callback(const Callable &p_callable, WindowID p_window) {
	window_event_callbacks[p_window] = p_callable;
}
void DisplayServerEGLOffscreen::window_set_input_event_callback(const Callable &p_callable, WindowID p_window) {
	input_event_callbacks[p_window] = p_callable;
}

void DisplayServerEGLOffscreen::window_set_input_text_callback(const Callable &p_callable, WindowID p_window) {
	input_text_callbacks[p_window] = p_callable;
}

void DisplayServerEGLOffscreen::window_set_drop_files_callback(const Callable &p_callable, WindowID p_window) {
	// Not supported
}

void DisplayServerEGLOffscreen::process_events() {
	Input::get_singleton()->flush_buffered_events();
}

void DisplayServerEGLOffscreen::_dispatch_input_events(const Ref<InputEvent> &p_event) {
	Ref<InputEventFromWindow> event_from_window = p_event;
	WindowID window_id = INVALID_WINDOW_ID;
	if (event_from_window.is_valid()) {
		window_id = event_from_window->get_window_id();
	}
	DisplayServerEGLOffscreen::get_singleton()->send_input_event(p_event, window_id);
}

void DisplayServerEGLOffscreen::send_input_event(const Ref<InputEvent> &p_event, WindowID p_id) const {
	if (p_id != INVALID_WINDOW_ID) {
		_window_callback(input_event_callbacks[p_id], p_event);
	} else {
		for (const KeyValue<WindowID, Callable> &E : input_event_callbacks) {
			_window_callback(E.value, p_event);
		}
	}
}

void DisplayServerEGLOffscreen::send_input_text(const String &p_text, WindowID p_id) const {
	_window_callback(input_text_callbacks[p_id], p_text);
}

void DisplayServerEGLOffscreen::send_window_event(DisplayServer::WindowEvent p_event, WindowID p_id) const {
	_window_callback(window_event_callbacks[p_id], int(p_event));
}

void DisplayServerEGLOffscreen::_window_callback(const Callable &p_callable, const Variant &p_arg) const {
	if (!p_callable.is_null()) {
		p_callable.call(p_arg);
	}
}

// MARK: - Input

// MARK: Touches

void DisplayServerEGLOffscreen::touch_press(int p_idx, int p_x, int p_y, bool p_pressed, bool p_double_click, DisplayServer::WindowID p_window) {
	Ref<InputEventScreenTouch> ev;
	ev.instantiate();

	ev->set_window_id(p_window);
	ev->set_index(p_idx);
	ev->set_pressed(p_pressed);
	ev->set_position(Vector2(p_x, p_y));
	ev->set_double_tap(p_double_click);
	perform_event(ev);
}

void DisplayServerEGLOffscreen::touch_drag(int p_idx, int p_prev_x, int p_prev_y, int p_x, int p_y, float p_pressure, Vector2 p_tilt, DisplayServer::WindowID p_window) {
	Ref<InputEventScreenDrag> ev;
	ev.instantiate();
	ev->set_window_id(p_window);
	ev->set_index(p_idx);
	ev->set_pressure(p_pressure);
	ev->set_tilt(p_tilt);
	ev->set_position(Vector2(p_x, p_y));
	ev->set_relative(Vector2(p_x - p_prev_x, p_y - p_prev_y));
	ev->set_relative_screen_position(ev->get_relative());
	perform_event(ev);
}

void DisplayServerEGLOffscreen::perform_event(const Ref<InputEvent> &p_event) {
	Input::get_singleton()->parse_input_event(p_event);
}

void DisplayServerEGLOffscreen::touches_canceled(int p_idx, DisplayServer::WindowID p_window) {
	touch_press(p_idx, -1, -1, false, false, p_window);
}

void DisplayServerEGLOffscreen::key(Key p_key, char32_t p_char, Key p_unshifted, Key p_physical, BitField<KeyModifierMask> p_modifiers, bool p_pressed, DisplayServer::WindowID p_window) {
	Ref<InputEventKey> ev;
	ev.instantiate();
	ev->set_window_id(p_window);
	ev->set_echo(false);
	ev->set_pressed(p_pressed);
	ev->set_keycode(fix_keycode(p_char, p_key));
	if (p_key != Key::SHIFT) {
		ev->set_shift_pressed(p_modifiers.has_flag(KeyModifierMask::SHIFT));
	}
	if (p_key != Key::CTRL) {
		ev->set_ctrl_pressed(p_modifiers.has_flag(KeyModifierMask::CTRL));
	}
	if (p_key != Key::ALT) {
		ev->set_alt_pressed(p_modifiers.has_flag(KeyModifierMask::ALT));
	}
	if (p_key != Key::META) {
		ev->set_meta_pressed(p_modifiers.has_flag(KeyModifierMask::META));
	}
	ev->set_key_label(p_unshifted);
	ev->set_physical_keycode(p_physical);
	ev->set_unicode(fix_unicode(p_char));
	perform_event(ev);
}

void DisplayServerEGLOffscreen::mouse_button(int p_x, int p_y, int p_button, bool p_pressed, int p_button_mask, DisplayServer::WindowID p_window) {
	last_mouse_position = Point2i(p_x, p_y);
	mouse_button_state = p_button_mask;
	Ref<InputEventMouseButton> ev;
	ev.instantiate();
	ev->set_window_id(p_window);
	ev->set_position(Vector2(p_x, p_y));
	ev->set_global_position(Vector2(p_x, p_y));
	ev->set_button_index((MouseButton)p_button);
	ev->set_pressed(p_pressed);
	ev->set_button_mask(p_button_mask);
	perform_event(ev);
}

void DisplayServerEGLOffscreen::mouse_motion(int p_x, int p_y, int p_rel_x, int p_rel_y, int p_button_mask, DisplayServer::WindowID p_window) {
	last_mouse_position = Point2i(p_x, p_y);
	mouse_button_state = p_button_mask;
	Ref<InputEventMouseMotion> ev;
	ev.instantiate();
	ev->set_window_id(p_window);
	ev->set_position(Vector2(p_x, p_y));
	ev->set_global_position(Vector2(p_x, p_y));
	ev->set_relative(Vector2(p_rel_x, p_rel_y));
	ev->set_button_mask(p_button_mask);
	perform_event(ev);
}

void DisplayServerEGLOffscreen::mouse_set_mode(MouseMode p_mode) {
	mouse_mode = p_mode;
}

DisplayServer::MouseMode DisplayServerEGLOffscreen::mouse_get_mode() const {
	return mouse_mode;
}

void DisplayServerEGLOffscreen::warp_mouse(const Point2i &p_position) {
	last_mouse_position = p_position;
}

Point2i DisplayServerEGLOffscreen::mouse_get_position() const {
	return last_mouse_position;
}

BitField<MouseButtonMask> DisplayServerEGLOffscreen::mouse_get_button_state() const {
	return mouse_button_state;
}

// MARK: -

bool DisplayServerEGLOffscreen::has_feature(Feature p_feature) const {
	switch (p_feature) {
#ifndef DISABLE_DEPRECATED
		case FEATURE_GLOBAL_MENU: {
			return (native_menu && native_menu->has_feature(NativeMenu::FEATURE_GLOBAL_MENU));
		} break;
#endif
		case FEATURE_MOUSE:
			return true;
		// case FEATURE_CURSOR_SHAPE:
		// case FEATURE_CUSTOM_CURSOR_SHAPE:
		// case FEATURE_HIDPI:
		// case FEATURE_ICON:
		// case FEATURE_IME:
		// case FEATURE_MOUSE:
		// case FEATURE_MOUSE_WARP:
		// case FEATURE_NATIVE_DIALOG:
		// case FEATURE_NATIVE_ICON:
		// case FEATURE_WINDOW_TRANSPARENCY:
		//case FEATURE_CLIPBOARD:
		//case FEATURE_KEEP_SCREEN_ON:
		//case FEATURE_ORIENTATION:
		//case FEATURE_VIRTUAL_KEYBOARD:
		//case FEATURE_TEXT_TO_SPEECH:
		case FEATURE_NATIVE_WINDOWS:
		case FEATURE_TOUCHSCREEN:
			return true;
		default:
			return false;
	}
}

String DisplayServerEGLOffscreen::get_name() const {
	return "egl-offscreen";
}

int DisplayServerEGLOffscreen::get_screen_count() const {
	return 1;
}

int DisplayServerEGLOffscreen::get_primary_screen() const {
	return 0;
}

Point2i DisplayServerEGLOffscreen::screen_get_position(int p_screen) const {
	return Size2i();
}

Size2i DisplayServerEGLOffscreen::screen_get_size(int p_screen) const {
	return window_get_size(MAIN_WINDOW_ID);
}

Rect2i DisplayServerEGLOffscreen::screen_get_usable_rect(int p_screen) const {
	return Rect2i(screen_get_position(p_screen), screen_get_size(p_screen));
}

int DisplayServerEGLOffscreen::screen_get_dpi(int p_screen) const {
	return 96;
}

float DisplayServerEGLOffscreen::screen_get_refresh_rate(int p_screen) const {
	return -1;
}

Vector<DisplayServer::WindowID> DisplayServerEGLOffscreen::get_window_list() const {
	Vector<DisplayServer::WindowID> list;
	list.push_back(MAIN_WINDOW_ID);
	return list;
}

DisplayServer::WindowID DisplayServerEGLOffscreen::get_window_at_screen_position(const Point2i &p_position) const {
	return MAIN_WINDOW_ID;
}

DisplayServer::WindowID DisplayServerEGLOffscreen::create_native_window(Ref<RenderingNativeSurface> p_native_surface) {
	ERR_FAIL_V_MSG(INVALID_WINDOW_ID, "Cannot create native window with current driver.");
	//TODO
}

bool DisplayServerEGLOffscreen::is_native_window(DisplayServer::WindowID p_id) {
	return true;
}

void DisplayServerEGLOffscreen::delete_native_window(DisplayServer::WindowID p_id) {
}

int64_t DisplayServerEGLOffscreen::window_get_native_handle(HandleType p_handle_type, WindowID p_window) const {
	switch (p_handle_type) {
		case DISPLAY_HANDLE: {
			return (int64_t)0;
		} break;
		case WINDOW_HANDLE: {
			return (int64_t)0;
		} break;
		case WINDOW_VIEW: {
			return 0;
		} break;
#ifdef GLES3_ENABLED
		case OPENGL_CONTEXT: {
			if (egl_manager) {
				return (int64_t)egl_manager->get_context(p_window);
			}
			return 0;
		} break;
#endif // GLES3_ENABLED
		default: {
			return 0;
		} break;
	}
}

void DisplayServerEGLOffscreen::window_attach_instance_id(ObjectID p_instance, WindowID p_window) {
	window_attached_instance_id[p_window] = p_instance;
}

ObjectID DisplayServerEGLOffscreen::window_get_attached_instance_id(WindowID p_window) const {
	return window_attached_instance_id[p_window];
}

void DisplayServerEGLOffscreen::window_set_title(const String &p_title, WindowID p_window) {
	// Not supported
}

int DisplayServerEGLOffscreen::window_get_current_screen(WindowID p_window) const {
	return SCREEN_OF_MAIN_WINDOW;
}

void DisplayServerEGLOffscreen::window_set_current_screen(int p_screen, WindowID p_window) {
	// Not supported
}

Point2i DisplayServerEGLOffscreen::window_get_position(WindowID p_window) const {
	return Point2i();
}

Point2i DisplayServerEGLOffscreen::window_get_position_with_decorations(WindowID p_window) const {
	return Point2i();
}

void DisplayServerEGLOffscreen::window_set_position(const Point2i &p_position, WindowID p_window) {
	// Probably not supported for single window iOS app
}

void DisplayServerEGLOffscreen::window_set_transient(WindowID p_window, WindowID p_parent) {
	// Not supported
}

void DisplayServerEGLOffscreen::window_set_max_size(const Size2i p_size, WindowID p_window) {
	// Not supported
}

Size2i DisplayServerEGLOffscreen::window_get_max_size(WindowID p_window) const {
	return main_window.rect.size;
}

void DisplayServerEGLOffscreen::gl_window_make_current(DisplayServer::WindowID p_window_id) {
#ifdef GLES3_ENABLED
	if (egl_manager) {
		if(egl_manager != nullptr){
			WindowData &wd = main_window;
			if(wd.id == -1){
				wd.id = MAIN_WINDOW_ID;
				// pick some initial size; pbuffer will be created at least 1×1
				const int w = wd.rect.size.x > 0 ? wd.rect.size.x : 1;
				const int h = wd.rect.size.y > 0 ? wd.rect.size.y : 1;
				Error we = egl_manager->window_create(MAIN_WINDOW_ID, /*native_display*/nullptr, /*native_window*/nullptr, w, h);
				ERR_FAIL_COND_MSG(we != OK, "EGL offscreen window_create failed.");
			}
		}
		egl_manager->window_make_current(MAIN_WINDOW_ID);
	}
#endif
}
void DisplayServerEGLOffscreen::release_rendering_thread() {
#ifdef GLES3_ENABLED
	if (egl_manager) {
		egl_manager->release_current();
	}
#endif
}
void DisplayServerEGLOffscreen::swap_buffers() {
#ifdef GLES3_ENABLED
	if (egl_manager) {
		egl_manager->swap_buffers();
	}
#endif
}
void DisplayServerEGLOffscreen::set_context(Context p_context) {
	print_verbose(vformat("Setting context %d.", p_context));
	context = p_context;
}

void DisplayServerEGLOffscreen::window_set_min_size(const Size2i p_size, WindowID p_window) {
	// Not supported
}

Size2i DisplayServerEGLOffscreen::window_get_min_size(WindowID p_window) const {
	return main_window.rect.size;
}

void DisplayServerEGLOffscreen::window_set_size(const Size2i p_size, WindowID p_window) {
	// Not supported
}

Size2i DisplayServerEGLOffscreen::window_get_size(WindowID p_window) const {
	return main_window.rect.size;
}

Size2i DisplayServerEGLOffscreen::window_get_size_with_decorations(WindowID p_window) const {
	return window_get_size(p_window);
}

void DisplayServerEGLOffscreen::window_set_mode(WindowMode p_mode, WindowID p_window) {
	// Not supported
}

DisplayServer::WindowMode DisplayServerEGLOffscreen::window_get_mode(WindowID p_window) const {
	return WindowMode::WINDOW_MODE_FULLSCREEN;
}

bool DisplayServerEGLOffscreen::window_is_maximize_allowed(WindowID p_window) const {
	return false;
}

void DisplayServerEGLOffscreen::window_set_flag(WindowFlags p_flag, bool p_enabled, WindowID p_window) {
	// Not supported
}

bool DisplayServerEGLOffscreen::window_get_flag(WindowFlags p_flag, WindowID p_window) const {
	return false;
}

void DisplayServerEGLOffscreen::window_request_attention(WindowID p_window) {
	// Not supported
}

void DisplayServerEGLOffscreen::window_move_to_foreground(WindowID p_window) {
	// Not supported
}

bool DisplayServerEGLOffscreen::window_is_focused(WindowID p_window) const {
	return true;
}

float DisplayServerEGLOffscreen::screen_get_max_scale() const {
	return screen_get_scale(SCREEN_OF_MAIN_WINDOW);
}

bool DisplayServerEGLOffscreen::window_can_draw(WindowID p_window) const {
	return true;
}

bool DisplayServerEGLOffscreen::can_any_window_draw() const {
	return true;
}

bool DisplayServerEGLOffscreen::is_touchscreen_available() const {
	return true;
}

void DisplayServerEGLOffscreen::resize_window(Size2i p_size, WindowID p_id) {
	Size2i size = p_size * content_scale;
	Variant resize_rect = Rect2i(Point2i(), size);
	_window_callback(window_resize_callbacks[p_id], resize_rect);
}

void DisplayServerEGLOffscreen::set_content_scale(float p_scale) {
	content_scale = p_scale;
}

void DisplayServerEGLOffscreen::window_set_vsync_mode(DisplayServer::VSyncMode p_vsync_mode, WindowID p_window) {
	// Not supported
}

DisplayServer::VSyncMode DisplayServerEGLOffscreen::window_get_vsync_mode(WindowID p_window) const {
	return DisplayServer::VSYNC_ENABLED;
}
