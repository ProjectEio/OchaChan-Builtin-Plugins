// Godot 3's normal cleanup walks a list populated in debug builds only.
// Keep scripts alive until all type and preloaded resource cycles are broken.
// This runs after the scene tree and live script instances have been released.
static List<Ref<GDScript>> *pending;
List<Ref<GDScript>> scripts;
pending = &scripts;
ObjectDB::debug_objects([](Object *obj) {
    GDScript *script = Object::cast_to<GDScript>(obj);
    if (script) pending->push_back(Ref<GDScript>(script));
});
pending = nullptr;
for (auto *entry = scripts.front(); entry; entry = entry->next()) {
    GDScript *script = entry->get().ptr();
    script->constants.clear();
    for (auto *member = script->member_indices.front(); member; member = member->next()) {
        member->get().data_type.script_type_ref.unref();
    }
    for (auto *method = script->member_functions.front(); method; method = method->next()) {
        GDScriptFunction *func = method->get();
        func->constants.clear();
        func->argument_types.clear();
        func->return_type.script_type_ref.unref();
    }
}
