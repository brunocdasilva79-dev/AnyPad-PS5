/*
 * PC test: a pretend PS5 interface. The few Mono and PUI calls the drawing part makes, answered by
 * plain C++ objects, with every wrong use counted (a widget used after it was taken off, a handle
 * that was freed, a second parent...). dump() writes the widgets, for telas.py to paint them.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "falso_pui.hpp"

#include "pui.hpp"

#include <map>
#include <math.h>
#include <string>
#include <string.h>
#include <vector>

struct MonoClass { std::string name; };
struct MonoMethod { std::string cls, name; };
struct MonoProperty { std::string cls, name; };
struct MonoString { std::string text; };
struct MonoDomain {};
struct MonoThread {};
struct MonoAssembly { std::string path; };
struct MonoImage { std::string path; };

struct MonoObject {
    std::string cls, name, uri;
    float x = 0, y = 0, w = 0, h = 0, op = 1, boxed = 0;
    bool vis = true, up = false, dead = false;
    MonoObject* parent = nullptr;
    std::vector<MonoObject*> kids;
};

namespace falso {
int g_wrong, g_calls, g_loads;
int g_strings, g_pictures_made, g_closed_theirs, g_thrown;
void (*g_on_load)() = nullptr;
void (*g_on_invoke)() = nullptr;
bool g_has_domain = true, g_has_dlls = true, g_fail_append = false;
bool g_base_properties = false;
void* g_update = nullptr;
void* g_guard = nullptr;
Pad g_pad;
static MonoDomain dom;
static MonoThread thr;
static std::vector<std::pair<MonoObject*, bool>> handles{{nullptr, false}};
static MonoObject* scene;
static std::vector<MonoObject*> all;

void wrong(const char* what) {
    ++g_wrong;
    fprintf(stderr, "WRONG USE: %s\n", what);
}

static MonoObject* ok(MonoObject* o, const char* what) {
    ++g_calls;
    if (!o) { wrong(what); static MonoObject none; return &none; }
    if (o->dead) wrong(what);
    return o;
}

static MonoObject* fresh(const char* cls) {
    MonoObject* o = new MonoObject;
    o->cls = cls;
    all.push_back(o);
    return o;
}

void open_game(float w, float h) {
    close_game();
    scene = fresh("Scene");
    MonoObject* r = fresh("Widget");
    r->w = w; r->h = h; r->up = true;
    scene->kids.push_back(r);
}

static void kill_tree(MonoObject* o) {
    o->dead = true;
    for (MonoObject* k : o->kids) kill_tree(k);
}

/* The Game scene can outlive the widget used during the loading screen. */
void replace_game_root(float w, float h) {
    kill_tree(scene->kids[0]);
    MonoObject* r = fresh("Widget");
    r->w = w; r->h = h; r->up = true;
    scene->kids[0] = r;
}

void resize_game_root(float w, float h) {
    scene->kids[0]->w = w;
    scene->kids[0]->h = h;
}

/* a interface limpa a tela do jogo sozinha: as nossas figuras deixam de valer, a raiz continua */
void interface_drops_pictures() {
    if (!scene) return;
    for (MonoObject* k : scene->kids[0]->kids) { kill_tree(k); k->parent = nullptr; }
    scene->kids[0]->kids.clear();
}

void close_game() {
    if (scene) kill_tree(scene);
    scene = nullptr;
}

/* like the real thing when a game closes: the pictures may still be taken off for a moment */
void close_game_softly() { scene = nullptr; }

/* figuras e telas presas; os textos presos contam a parte */
static std::vector<const void*> texts;
static bool is_text(const void* p) { for (const void* t : texts) if (t == p) return true; return false; }
int handles_open() {
    int n = 0;
    for (auto& h : handles) n += h.first != nullptr && !is_text(h.first);
    return n;
}
int texts_held() {
    int n = 0;
    for (auto& h : handles) n += h.first != nullptr && is_text(h.first);
    return n;
}

int pictures() { return scene ? (int)scene->kids[0]->kids.size() : 0; }

static MonoObject* find(const char* name) {
    if (scene)
        for (MonoObject* k : scene->kids[0]->kids)
            if (k->name == name) return k;
    return nullptr;
}

Look look(const char* name) {
    MonoObject* o = find(name);
    if (!o) return {};
    return {true, o->vis, o->x, o->y, o->w, o->h, o->op, o->uri};
}

void leftover(const char* name) {
    MonoObject* o = fresh("ImageBox");
    o->name = name;
    o->parent = scene->kids[0];
    scene->kids[0]->kids.push_back(o);
}

void dump(FILE* f, const char* label) {
    fprintf(f, "{\"label\":\"%s\",\"w\":%g,\"h\":%g,\"pics\":[", label,
            (double)(scene ? scene->kids[0]->w : 0), (double)(scene ? scene->kids[0]->h : 0));
    bool first = true;
    if (scene)
        for (MonoObject* k : scene->kids[0]->kids) {
            if (!k->vis || k->op <= 0) continue;
            fprintf(f, "%s[\"%s\",%.3f,%.3f,%.3f,%.3f,%.4f]", first ? "" : ",", k->uri.c_str(),
                    (double)k->x, (double)k->y, (double)k->w, (double)k->h, (double)k->op);
            first = false;
        }
    fprintf(f, "]}\n");
}

/* ---- the compiled methods */
static void set_x(MonoObject* o, float v) { ok(o, "X")->x = v; }
static void set_y(MonoObject* o, float v) { ok(o, "Y")->y = v; }
static void set_w(MonoObject* o, float v) { ok(o, "Width")->w = v; }
static void set_h(MonoObject* o, float v) { ok(o, "Height")->h = v; }
static void set_op(MonoObject* o, float v) {
    if (!(v >= 0 && v <= 1)) wrong("opacity out of range");
    ok(o, "Opacity")->op = v;
}
static void set_vis(MonoObject* o, bool v) { ok(o, "Visible")->vis = v; }
static void set_name(MonoObject* o, MonoString* s) { ok(o, "Name")->name = s->text; }
static MonoObject* find_by_name(MonoObject* o, MonoString* s) {
    for (MonoObject* k : ok(o, "FindWidgetByName")->kids)
        if (k->name == s->text) return k;
    return nullptr;
}
} // namespace falso

using namespace falso;

extern "C" {
MonoDomain* mono_get_root_domain() { return g_has_domain ? &dom : nullptr; }
MonoDomain* mono_domain_get() { return &dom; }
MonoThread* mono_thread_attach(MonoDomain*) { return &thr; }
MonoAssembly* mono_domain_assembly_open(MonoDomain*, const char* path) {
    return g_has_dlls ? new MonoAssembly{path} : nullptr;
}
MonoImage* mono_assembly_get_image(MonoAssembly* a) { return new MonoImage{a->path}; }
MonoClass* mono_class_from_name(MonoImage* i, const char* ns, const char* name) {
    static const char* known[][3] = {
        {"/system_ex/common_ex/lib/Sce.PlayStation.PUI.dll", "Sce.PlayStation.PUI.UI2", "ImageBox"},
        {"/system_ex/common_ex/lib/Sce.PlayStation.PUI.dll", "Sce.PlayStation.PUI.UI2", "Widget"},
        {"/system_ex/common_ex/lib/Sce.PlayStation.PUI.dll", "Sce.PlayStation.PUI.UI2", "Scene"},
        {"/system_ex/common_ex/lib/Sce.PlayStation.PUI.dll", "Sce.PlayStation.PUI", "Application"},
        {"/system_ex/common_ex/lib/Sce.PlayStation.Core.dll", "Sce.PlayStation.Core.Runtime", "Diagnostics"},
        {"/system_ex/common_ex/lib/Sce.Vsh.ShellUI.AppSystem.dll", "Sce.Vsh.ShellUI.AppSystem", "LayerManager"}};
    for (auto& k : known)
        if (i->path == k[0] && !strcmp(ns, k[1]) && !strcmp(name, k[2])) {
            static std::map<std::string, MonoClass*> made;
            MonoClass*& c = made[name];
            if (!c) c = new MonoClass{name};
            return c;
        }
    wrong(name);
    return nullptr;
}
MonoMethod* mono_class_get_method_from_name(MonoClass* c, const char* name, int n) {
    if (n == 1 && ((c->name == "LayerManager" && !strcmp(name, "FindContainerSceneByPath")) ||
                   (c->name == "Widget" && (!strcmp(name, "AppendChild") || !strcmp(name, "RemoveChild") ||
                                            !strcmp(name, "FindWidgetByName"))) ||
                   (c->name == "ImageBox" && !strcmp(name, "LoadAsync"))))
        return new MonoMethod{c->name, name};
    if (n == 0 && ((c->name == "Application" && !strcmp(name, "Update")) ||
                   (c->name == "Diagnostics" && !strcmp(name, "CheckRunningOnMainThread"))))
        return new MonoMethod{c->name, name};
    wrong(name);
    return nullptr;
}
MonoProperty* mono_class_get_property_from_name(MonoClass* c, const char* name) {
    if (g_base_properties && c->name == "ImageBox")
        return nullptr;
    static const char* of_widget[] = {"X", "Y", "Width", "Height", "Opacity", "Visible", "Name"};
    if (c->name == "Scene" && !strcmp(name, "RootWidget"))
        return new MonoProperty{c->name, name};
    if (c->name == "ImageBox" || c->name == "Widget")
        for (const char* p : of_widget)
            if (!strcmp(p, name))
                return new MonoProperty{c->name, name};
    wrong(name);
    return nullptr;
}
MonoMethod* mono_property_get_get_method(MonoProperty* p) { return new MonoMethod{p->cls, "get_" + p->name}; }
MonoMethod* mono_property_get_set_method(MonoProperty* p) { return new MonoMethod{p->cls, "set_" + p->name}; }
MonoObject* mono_runtime_invoke(MonoMethod* m, void* self, void** args, MonoObject** exception) {
    MonoObject* o = static_cast<MonoObject*>(self);
    if (g_on_invoke) g_on_invoke();
    if (m->name == "FindContainerSceneByPath") {
        if (static_cast<MonoString*>(args[0])->text != "Game") wrong("scene path");
        return scene;
    }
    if (m->name == "get_RootWidget") return o->kids[0];   /* also of a scene that is going away */
    if (m->name == "get_Width" || m->name == "get_Height") {
        MonoObject* b = fresh("Single");
        b->boxed = m->name == "get_Width" ? o->w : o->h;
        return b;
    }
    if (m->name == "LoadAsync") {
        ok(o, "LoadAsync")->uri = static_cast<MonoString*>(args[0])->text;
        ++g_loads;
        if (g_on_load) g_on_load();
        return nullptr;
    }
    /* mexer numa figura que a interface ja jogou fora: ela solta uma excecao, e quem chamou precisa segurar */
    static MonoObject dead;
    if (m->name.rfind("set_", 0) == 0 && o && o->dead) { ++g_thrown; *exception = &dead; return nullptr; }
    if (m->name == "set_Visible") { set_vis(o, *static_cast<uint8_t*>(args[0]) != 0); return nullptr; }
    if (m->name == "set_Name") { set_name(o, static_cast<MonoString*>(args[0])); return nullptr; }
    if (m->name == "FindWidgetByName") return find_by_name(o, static_cast<MonoString*>(args[0]));
    static const std::map<std::string, void (*)(MonoObject*, float)> floats = {
        {"set_X", set_x}, {"set_Y", set_y}, {"set_Width", set_w}, {"set_Height", set_h}, {"set_Opacity", set_op}};
    if (auto f = floats.find(m->name); f != floats.end()) { f->second(o, *static_cast<float*>(args[0])); return nullptr; }
    MonoObject* kid = static_cast<MonoObject*>(args[0]);
    if (m->name == "RemoveChild" && kid->dead) { ++g_thrown; *exception = &dead; return nullptr; }
    if (m->name == "AppendChild") {
        ok(o, "AppendChild to");
        ok(kid, "AppendChild");
        if (kid->parent) wrong("AppendChild of a widget that has a parent");
        if (g_fail_append) { static MonoObject ex; *exception = &ex; return nullptr; }
        kid->parent = o;
        o->kids.push_back(kid);
        return nullptr;
    }
    if (m->name == "RemoveChild") {
        if (kid->parent != o) wrong("RemoveChild of someone else's child");
        for (size_t i = 0; i < o->kids.size(); ++i)
            if (o->kids[i] == kid) { o->kids.erase(o->kids.begin() + (long)i); break; }
        kid->parent = nullptr;
        kid->dead = true;
        return nullptr;
    }
    wrong(m->name.c_str());
    return nullptr;
}
MonoString* mono_string_new(MonoDomain*, const char* s) {
    ++g_strings;
    MonoString* t = new MonoString{s};
    if (!strcmp(s, "Game")) falso::texts.push_back(t);      /* o unico que pode ficar preso */
    return t;
}
MonoObject* mono_object_new(MonoDomain*, MonoClass* c) { g_pictures_made += c->name == "ImageBox"; return fresh(c->name.c_str()); }
void mono_runtime_object_init(MonoObject* o) { ok(o, "init")->up = true; }
void* mono_object_unbox(MonoObject* o) { return &o->boxed; }
void* mono_compile_method(MonoMethod* m) {
    if (m->name == "Update") return g_update;
    if (m->name == "CheckRunningOnMainThread") return g_guard;
    static const std::map<std::string, void*> f = {
        {"set_X", (void*)set_x}, {"set_Y", (void*)set_y}, {"set_Width", (void*)set_w}, {"set_Height", (void*)set_h},
        {"set_Opacity", (void*)set_op}, {"set_Visible", (void*)set_vis}, {"set_Name", (void*)set_name},
        {"FindWidgetByName", (void*)find_by_name}};
    auto i = f.find(m->name);
    if (i != f.end()) return i->second;
    wrong(m->name.c_str());
    return nullptr;
}
uint32_t mono_gchandle_new(MonoObject* o, int pinned) {
    if (!pinned) wrong("a handle that does not hold the object in place");
    handles.push_back({o, true});
    return (uint32_t)handles.size() - 1;
}
MonoObject* mono_gchandle_get_target(uint32_t h) {
    if (h >= handles.size() || !handles[h].second) { wrong("a freed handle"); return nullptr; }
    return handles[h].first;
}
void mono_gchandle_free(uint32_t h) {
    if (h >= handles.size() || !handles[h].second) { wrong("handle freed twice"); return; }
    handles[h] = {nullptr, false};
}

/* ---- the PS5's own reading of the controller */
int scePadOpen(int user, int type, int index, const void*) {
    if (user != g_pad.user || type || index) wrong("scePadOpen");
    return g_pad.open ? 7 : g_pad.shared ? -2 : -1;
}
int scePadGetHandle(int, int, int) { return g_pad.shared ? 9 : -1; }
int scePadClose(int h) {
    if (h != 7 && h != 9) wrong("scePadClose");
    g_closed_theirs += h == 9;          /* 9 e o controle que a propria interface abriu */
    ++g_pad.closed;
    return 0;
}
int scePadReadState(int h, void* d) {
    if (h != 7 && h != 9) wrong("scePadReadState");
    ++g_pad.reads;
    if (g_pad.fails) return -1;
    memset(d, 0, 0x78);
    unsigned char* p = static_cast<unsigned char*>(d);
    memcpy(p, &g_pad.buttons, 4);
    p[4] = g_pad.lx; p[5] = g_pad.ly; p[6] = g_pad.rx; p[7] = g_pad.ry; p[8] = g_pad.l2; p[9] = g_pad.r2;
    p[0x34] = g_pad.fingers;
    memcpy(p + 0x3c, &g_pad.x, 2);
    memcpy(p + 0x3e, &g_pad.y, 2);
    memcpy(p + 0x4c, &g_pad.connected, 4);
    return 0;
}
int sceUserServiceGetForegroundUser(int* user) { *user = g_pad.user; return g_pad.user == -1 ? -1 : 0; }
}
