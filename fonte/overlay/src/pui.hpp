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
#pragma once

#include <stdint.h>

struct MonoDomain;
struct MonoThread;
struct MonoAssembly;
struct MonoImage;
struct MonoClass;
struct MonoMethod;
struct MonoProperty;
struct MonoObject;
struct MonoString;

extern "C" {
MonoDomain* mono_get_root_domain();
MonoDomain* mono_domain_get();
MonoThread* mono_thread_attach(MonoDomain*);
MonoAssembly* mono_domain_assembly_open(MonoDomain*, const char*);
MonoImage* mono_assembly_get_image(MonoAssembly*);
MonoClass* mono_class_from_name(MonoImage*, const char*, const char*);
MonoMethod* mono_class_get_method_from_name(MonoClass*, const char*, int);
MonoProperty* mono_class_get_property_from_name(MonoClass*, const char*);
MonoMethod* mono_property_get_get_method(MonoProperty*);
MonoMethod* mono_property_get_set_method(MonoProperty*);
MonoObject* mono_runtime_invoke(MonoMethod*, void*, void**, MonoObject**);
MonoString* mono_string_new(MonoDomain*, const char*);
MonoObject* mono_object_new(MonoDomain*, MonoClass*);
void mono_runtime_object_init(MonoObject*);
void* mono_object_unbox(MonoObject*);
void* mono_compile_method(MonoMethod*);
uint32_t mono_gchandle_new(MonoObject*, int);
MonoObject* mono_gchandle_get_target(uint32_t);
void mono_gchandle_free(uint32_t);
}

namespace anypad {

void log_line(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void record_stage(const char* stage);
uint32_t now_ms();

namespace pui {

constexpr const char* kCoreDll = "/system_ex/common_ex/lib/Sce.PlayStation.Core.dll";

/* Attach this thread to the interface's runtime and find what the drawing uses. */
bool attach();
MonoImage* open_image(const char* path);
MonoImage* toolkit();

/*
 * The scene of the running game: -1 no game, 0 the same as before, 1 a new one. Before it moves on
 * to a new one, `leaving` gets the old one's widget (or null), to take the pictures off it.
 */
int look_for_game(void (*leaving)(MonoObject* old_root));
MonoObject* root();                      /* the widget everything is put on */
float number(MonoObject* widget, const char* property);

/* A picture on the screen, held so that the collector never moves it. */
uint32_t add_picture(MonoObject* root, const char* id, const char* uri, float x, float y, float w, float h);
void remove_picture(MonoObject* root, uint32_t& handle);
void remove_named(MonoObject* root, const char* id);

bool setters();                          /* the direct calls below are ready */
void place(uint32_t handle, float x, float y);
void size(uint32_t handle, float w, float h);
void opacity(uint32_t handle, float o);
void visible(uint32_t handle, bool on);

} // namespace pui
} // namespace anypad
