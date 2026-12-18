/* Prints a plugin's parameter table the way a host reads it, one line per
   parameter, tab-separated:
     name  min  max  default  stepped  enum  text@min  text@mid  text@max
   for crossparams.py, which compares Swell's and Shoal's. Takes the first
   plugin in the bundle's factory, so it needs nothing product-specific. */
#include <stdio.h>
#include <string.h>
#include <dlfcn.h>
#include <clap/clap.h>

static const void* no_ext(const clap_host_t* h, const char* id){ (void)h; (void)id; return NULL; }
static void no_req(const clap_host_t* h){ (void)h; }

int main(int argc, char** argv){
  if (argc < 2){ fprintf(stderr, "usage: paramdump <plugin binary>\n"); return 2; }
  void* lib = dlopen(argv[1], RTLD_LOCAL | RTLD_NOW);
  if (!lib){ fprintf(stderr, "dlopen failed: %s\n", dlerror()); return 2; }
  const clap_plugin_entry_t* e = (const clap_plugin_entry_t*)dlsym(lib, "clap_entry");
  if (!e || !e->init(argv[1])){ fprintf(stderr, "no clap_entry\n"); return 2; }
  const clap_plugin_factory_t* f =
      (const clap_plugin_factory_t*)e->get_factory(CLAP_PLUGIN_FACTORY_ID);
  const clap_plugin_descriptor_t* d = f ? f->get_plugin_descriptor(f, 0) : NULL;
  if (!d){ fprintf(stderr, "no plugin in the factory\n"); return 2; }
  clap_host_t host; memset(&host, 0, sizeof host);
  host.clap_version = (clap_version_t)CLAP_VERSION_INIT;
  host.name = "paramdump"; host.vendor = "t"; host.url = "t"; host.version = "1";
  host.get_extension = no_ext;
  host.request_restart = no_req; host.request_process = no_req; host.request_callback = no_req;
  const clap_plugin_t* p = f->create_plugin(f, &host, d->id);
  if (!p || !p->init(p)){ fprintf(stderr, "create failed\n"); return 2; }
  const clap_plugin_params_t* pp = (const clap_plugin_params_t*)p->get_extension(p, CLAP_EXT_PARAMS);
  if (!pp){ fprintf(stderr, "no params extension\n"); return 2; }
  const uint32_t n = pp->count(p);
  for (uint32_t i = 0; i < n; i++){
    clap_param_info_t in; memset(&in, 0, sizeof in);
    if (!pp->get_info(p, i, &in)) continue;
    if (in.flags & CLAP_PARAM_IS_HIDDEN) continue;
    const int stepped = (in.flags & CLAP_PARAM_IS_STEPPED) ? 1 : 0;
    double mid = (in.min_value + in.max_value) / 2;
    if (stepped) mid = (double)(long)(mid + 0.5);
    char t[3][64];
    const double at[3] = { in.min_value, mid, in.max_value };
    for (int k = 0; k < 3; k++)
      if (!pp->value_to_text(p, in.id, at[k], t[k], sizeof t[k])) strcpy(t[k], "?");
    printf("%s\t%g\t%g\t%g\t%d\t%d\t%s\t%s\t%s\n", in.name, in.min_value, in.max_value,
           in.default_value, stepped, (in.flags & CLAP_PARAM_IS_ENUM) ? 1 : 0, t[0], t[1], t[2]);
  }
  p->destroy(p);
  e->deinit();
  return 0;
}
