/*
 * AnyPad overlay: the little of the PS5 interface's toolkit (PUI, on Mono) that the drawing needs.
 * Taken from commonfps_shellui.cpp of ps5-dualsense-overlay, which works on this firmware.
 *
 * Copyright (C) 2026 porhe911 (Common FPS for PS5)
 * Modifications Copyright (C) 2026 khalifa007 (SimpleFPS)
 * Modifications Copyright (C) 2026 erickdavestech (ps5-dualsense-overlay)
 * Modifications Copyright (C) 2026 AnyPad PS5
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "pui.hpp"

#include <cstdio>
#include <cstring>

namespace anypad::pui {
namespace {

constexpr const char* kPuiDll = "/system_ex/common_ex/lib/Sce.PlayStation.PUI.dll";
constexpr const char* kAppSystemDll = "/system_ex/common_ex/lib/Sce.Vsh.ShellUI.AppSystem.dll";
constexpr const char* kUi2 = "Sce.PlayStation.PUI.UI2";

MonoDomain* g_domain;
MonoImage* g_pui;
MonoMethod* g_find_scene;
uint32_t g_root;

using FloatSetter = void (*)(MonoObject*, float);
using BoolSetter = void (*)(MonoObject*, bool);
FloatSetter g_x, g_y, g_w, g_h, g_op;
BoolSetter g_vis;

MonoObject* target(uint32_t handle) {
    return handle ? mono_gchandle_get_target(handle) : nullptr;
}

void release(uint32_t& handle) {
    if (handle)
        mono_gchandle_free(handle);
    handle = 0;
}

bool hold(uint32_t& handle, MonoObject* object) {
    if (!object)
        return false;
    if (target(handle) == object)
        return true;
    release(handle);
    handle = mono_gchandle_new(object, 1);
    return handle && target(handle) == object;
}

MonoClass* widget_class(const char* name) {
    return g_pui ? mono_class_from_name(g_pui, kUi2, name) : nullptr;
}

MonoMethod* getter(MonoClass* c, const char* name) {
    MonoProperty* p = c ? mono_class_get_property_from_name(c, name) : nullptr;
    return p ? mono_property_get_get_method(p) : nullptr;
}

MonoMethod* setter(MonoClass* c, const char* name) {
    if (!c)
        return nullptr;
    MonoProperty* p = mono_class_get_property_from_name(c, name);
    MonoMethod* method = p ? mono_property_get_set_method(p) : nullptr;
    if (method)
        return method;
    /* ImageBox inherits the layout and visibility properties from Widget.
       Some runtimes only expose them on the declaring class. */
    MonoClass* base = widget_class("Widget");
    p = base && base != c ? mono_class_get_property_from_name(base, name) : nullptr;
    return p ? mono_property_get_set_method(p) : nullptr;
}

void* compiled(MonoMethod* m) {
    return m ? mono_compile_method(m) : nullptr;
}

MonoObject* invoke(MonoMethod* m, MonoObject* self, void** args, bool* failed = nullptr) {
    MonoObject* exception = nullptr;
    MonoObject* r = m ? mono_runtime_invoke(m, self, args, &exception) : nullptr;
    if (failed)
        *failed = !m || exception;
    return exception ? nullptr : r;
}

template <typename T>
bool put(MonoClass* c, MonoObject* o, const char* name, T value) {
    void* f = compiled(setter(c, name));
    if (!f)
        return false;
    reinterpret_cast<void (*)(MonoObject*, T)>(f)(o, value);
    return true;
}

bool child(const char* method, MonoObject* parent, MonoObject* widget) {
    MonoClass* c = widget_class("Widget");
    MonoMethod* m = c && parent && widget ? mono_class_get_method_from_name(c, method, 1) : nullptr;
    void* args[1] = {widget};
    bool failed = false;
    invoke(m, parent, args, &failed);
    return !failed;
}

} // namespace

MonoImage* open_image(const char* path) {
    if (!g_domain || !path)
        return nullptr;
    MonoAssembly* a = mono_domain_assembly_open(g_domain, path);
    if (!a && std::strncmp(path, "/system_ex/common_ex/lib/", 25) == 0) {
        char alt[160];
        std::snprintf(alt, sizeof alt, "/system/common/lib/%s", path + 25);
        a = mono_domain_assembly_open(g_domain, alt);
    }
    return a ? mono_assembly_get_image(a) : nullptr;
}

MonoImage* toolkit() { return g_pui; }

bool attach() {
    record_stage("mono_root_call");
    g_domain = mono_get_root_domain();
    if (!g_domain) {
        log_line("no Mono domain yet");
        return false;
    }
    mono_thread_attach(g_domain);
    record_stage("mono_attached");

    g_pui = open_image(kPuiDll);
    MonoImage* app = open_image(kAppSystemDll);
    if (!g_pui || !app) {
        log_line("toolkit not open: pui=%d app=%d", g_pui != nullptr, app != nullptr);
        return false;
    }
    record_stage("managed_images_ready");

    MonoClass* layers = mono_class_from_name(app, "Sce.Vsh.ShellUI.AppSystem", "LayerManager");
    g_find_scene = layers ? mono_class_get_method_from_name(layers, "FindContainerSceneByPath", 1) : nullptr;
    if (!g_find_scene) {
        log_line("FindContainerSceneByPath not found");
        return false;
    }
    return true;
}

MonoObject* game_root(void (*leaving)(MonoObject* old_root)) {
    if (!g_domain || !g_find_scene)
        return nullptr;
    static MonoMethod* get;
    if (!get)
        get = getter(widget_class("Scene"), "RootWidget");
    MonoDomain* active = mono_domain_get();
    if (!active) {
        mono_thread_attach(g_domain);
        active = g_domain;
    }
    void* args[1] = {mono_string_new(active, "Game")};
    MonoObject* scene = invoke(g_find_scene, nullptr, args);
    MonoObject* root = scene ? invoke(get, scene, nullptr) : nullptr;
    MonoObject* old = target(g_root);
    if (old == root)
        return root;

    /* A loading screen can be replaced without replacing the scene. Keep both
       parents pinned until the last picture has been removed from the old one. */
    uint32_t next = 0;
    if (root && !hold(next, root)) {
        release(next);
        return nullptr;
    }
    if (old)
        leaving(old);
    release(g_root);
    g_root = next;
    return root;
}

float number(MonoObject* widget, const char* property) {
    MonoObject* boxed = widget ? invoke(getter(widget_class("Widget"), property), widget, nullptr) : nullptr;
    void* v = boxed ? mono_object_unbox(boxed) : nullptr;
    return v ? *static_cast<float*>(v) : 0.0f;
}

bool setters() {
    if (g_vis)
        return true;
    MonoClass* c = widget_class("ImageBox");
    g_x = reinterpret_cast<FloatSetter>(compiled(setter(c, "X")));
    g_y = reinterpret_cast<FloatSetter>(compiled(setter(c, "Y")));
    g_w = reinterpret_cast<FloatSetter>(compiled(setter(c, "Width")));
    g_h = reinterpret_cast<FloatSetter>(compiled(setter(c, "Height")));
    g_op = reinterpret_cast<FloatSetter>(compiled(setter(c, "Opacity")));
    BoolSetter vis = reinterpret_cast<BoolSetter>(compiled(setter(c, "Visible")));
    if (g_x && g_y && g_w && g_h && g_op)
        g_vis = vis;
    return g_vis != nullptr;
}

uint32_t add_picture(MonoObject* parent, const char* id, const char* uri, float x, float y, float w, float h) {
    MonoClass* c = widget_class("ImageBox");
    MonoObject* box = c ? mono_object_new(g_domain, c) : nullptr;
    uint32_t handle = 0;
    if (!hold(handle, box))
        return 0;
    mono_runtime_object_init(box);
    bool ok = put(c, box, "Name", mono_string_new(g_domain, id));
    ok &= put(c, box, "X", x);
    ok &= put(c, box, "Y", y);
    ok &= put(c, box, "Width", w);
    ok &= put(c, box, "Height", h);
    void* args[1] = {mono_string_new(g_domain, uri)};
    bool failed = false;
    invoke(mono_class_get_method_from_name(c, "LoadAsync", 1), box, args, &failed);
    g_op(box, 0.0f);
    g_vis(box, false);
    if (!ok || failed || !child("AppendChild", parent, box)) {
        log_line("picture %s failed: properties %d load %d", id, ok, !failed);
        release(handle);
    }
    return handle;
}

void remove_picture(MonoObject* parent, uint32_t& handle) {
    MonoObject* w = target(handle);
    if (w && parent)
        child("RemoveChild", parent, w);
    release(handle);
}

void remove_named(MonoObject* parent, const char* id) {
    MonoClass* c = widget_class("Widget");
    void* f = c && parent ? compiled(mono_class_get_method_from_name(c, "FindWidgetByName", 1)) : nullptr;
    if (!f)
        return;
    MonoObject* w = reinterpret_cast<MonoObject* (*)(MonoObject*, MonoString*)>(f)(parent, mono_string_new(g_domain, id));
    if (w)
        child("RemoveChild", parent, w);
}

void place(uint32_t handle, float x, float y) {
    if (MonoObject* w = target(handle)) {
        g_x(w, x);
        g_y(w, y);
    }
}

void size(uint32_t handle, float w, float h) {
    if (MonoObject* o = target(handle)) {
        g_w(o, w);
        g_h(o, h);
    }
}

void opacity(uint32_t handle, float v) {
    if (MonoObject* w = target(handle))
        g_op(w, v);
}

void visible(uint32_t handle, bool on) {
    if (MonoObject* w = target(handle))
        g_vis(w, on);
}

} // namespace anypad::pui
