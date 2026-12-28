/* Upstream runs each case in a process of its own; here they share one, so what a case left in
 * the file's variables is cleared before the next. */
#define main upstream_main
#include "../../third_party/psprecomp/tests/test_thread_lifecycle.c"
#undef main
int main_lifecycle(int argc, char **argv) {
    stage = checkpoint = deliveries = finish = 0;
    handler_created = 0;
    return upstream_main(argc, argv);
}
