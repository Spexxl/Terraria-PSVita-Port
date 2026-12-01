#ifndef TERRARIA_MONO_API_H
#define TERRARIA_MONO_API_H

/* Minimal public embedding ABI, as declared by Mono 6.x mini/jit.h and
 * metadata/{assembly,appdomain,mono-config,mono-debug,debug-helpers}.h.
 * The bootstrap runtime archive ships without development headers. */
typedef struct _MonoDomain MonoDomain;
typedef struct _MonoAssembly MonoAssembly;
typedef struct _MonoObject MonoObject;
typedef struct _MonoClass MonoClass;

typedef enum {
    MONO_AOT_MODE_NORMAL = 1,
    MONO_AOT_MODE_INTERP_ONLY = 8
} MonoAotMode;

void mono_set_dirs(const char *, const char *);
void mono_set_assemblies_path_direct(char **);
void mono_config_parse_memory(const char *);
void mono_jit_set_aot_mode(MonoAotMode);
MonoDomain *mono_jit_init_version(const char *, const char *);
MonoAssembly *mono_domain_assembly_open(MonoDomain *, const char *);
int mono_jit_exec(MonoDomain *, MonoAssembly *, int, char **);
void mono_jit_cleanup(MonoDomain *);
long long mono_gc_get_heap_size(void);
long long mono_gc_get_used_size(void);
void mono_threads_set_default_stacksize(unsigned int);
void mono_trace_set_print_handler(void (*)(const char *, int));
void mono_trace_set_printerr_handler(void (*)(const char *, int));
void mono_trace_set_log_handler(void (*)(const char *, const char *, const char *, int, void *), void *);
void mono_trace_set_level_string(const char *);
void mono_install_unhandled_exception_hook(void (*)(MonoObject *, void *), void *);
MonoClass *mono_object_get_class(MonoObject *);
const char *mono_class_get_name(MonoClass *);
const char *mono_class_get_namespace(MonoClass *);

/* Native resolver exported by the installed Vita Mono bootstrap dependency. */
void vita_native_install(void);
int vita_native_register_library(const char *, const void *);
#endif
