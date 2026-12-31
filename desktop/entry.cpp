#include <clap/clap.h>
bool CLAP_ABI fizrInit(const char *);
void CLAP_ABI fizrDeinit();
const void *CLAP_ABI fizrFactory(const char *);
extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry = {CLAP_VERSION, fizrInit, fizrDeinit,
                                                               fizrFactory};
