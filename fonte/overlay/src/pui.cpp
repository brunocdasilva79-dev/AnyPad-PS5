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

MonoMethod *g_x, *g_y, *g_w, *g_h, *g_op, *g_vis, *g_name;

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

MonoObject* invoke(MonoMethod* m, MonoObject* self, void** args, bool* failed = nullptr) {
    MonoObject* exception = nullptr;
    MonoObject* r = m ? mono_runtime_invoke(m, self, args, &exception) : nullptr;
    if (failed)
        *failed = !m || exception;
    return exception ? nullptr : r;
}

/*
 * Muda uma propriedade passando pelo Mono, com rede embaixo. A v2 chamava direto o código da
 * interface: se ela já tivesse jogado a figura fora, a exceção não tinha quem segurasse e levava a
 * interface junto. Aqui ela volta como um "não".
 */
bool put(MonoMethod* m, MonoObject* o, void* value) {
    void* args[1] = {value};
    bool failed = false;
    invoke(m, o, args, &failed);
    return !failed;
}

bool put(MonoMethod* m, MonoObject* o, float value) { return put(m, o, static_cast<void*>(&value)); }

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
    /* o nome é feito uma vez e fica preso: um texto novo por desenho era lixo para a interface juntar */
    static uint32_t name;
    if (!name)
        hold(name, reinterpret_cast<MonoObject*>(mono_string_new(active, "Game")));
    void* args[1] = {target(name)};
    if (!args[0])
        return nullptr;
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
    g_x = setter(c, "X");
    g_y = setter(c, "Y");
    g_w = setter(c, "Width");
    g_h = setter(c, "Height");
    g_op = setter(c, "Opacity");
    g_name = setter(c, "Name");
    MonoMethod* vis = setter(c, "Visible");
    if (g_x && g_y && g_w && g_h && g_op && g_name)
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
    uint8_t hidden = 0;
    bool ok = put(g_name, box, static_cast<void*>(mono_string_new(g_domain, id)));
    ok &= put(g_x, box, x) && put(g_y, box, y) && put(g_w, box, w) && put(g_h, box, h);
    ok &= put(g_op, box, 0.0f) && put(g_vis, box, static_cast<void*>(&hidden));
    void* args[1] = {mono_string_new(g_domain, uri)};
    bool failed = false;
    invoke(mono_class_get_method_from_name(c, "LoadAsync", 1), box, args, &failed);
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
    MonoMethod* find = c && parent ? mono_class_get_method_from_name(c, "FindWidgetByName", 1) : nullptr;
    if (!find)
        return;
    void* args[1] = {mono_string_new(g_domain, id)};
    MonoObject* w = invoke(find, parent, args);
    if (w)
        child("RemoveChild", parent, w);
}

bool place(uint32_t handle, float x, float y) {
    MonoObject* w = target(handle);
    return !w || (put(g_x, w, x) && put(g_y, w, y));
}

bool size(uint32_t handle, float w, float h) {
    MonoObject* o = target(handle);
    return !o || (put(g_w, o, w) && put(g_h, o, h));
}

bool opacity(uint32_t handle, float v) {
    MonoObject* w = target(handle);
    return !w || put(g_op, w, v);
}

bool visible(uint32_t handle, bool on) {
    MonoObject* w = target(handle);
    uint8_t v = on;
    return !w || put(g_vis, w, static_cast<void*>(&v));
}

} // namespace anypad::pui
