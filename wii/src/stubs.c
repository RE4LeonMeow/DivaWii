/* What this build leaves out: network play. */
#include <psprecomp/hle.h>
void psp_netadhoc_register(void) {}
void psp_netadhoc_deliver(void) {}
int psp_netadhoc_netconf(uint32_t action, uint32_t param) { (void)action; (void)param; return -1; }
void psp_netadhoc_set_nickname(const char *name) { (void)name; }
const char *psp_netadhoc_nickname(void) { return "Wii"; }
