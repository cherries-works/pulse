#include <criterion/criterion.h>

#include "parse.h"
#include "args.h"

Test(process, counts_running_processes_independently_of_display_limit) {
    Process processes[MAX_PROCESSES] = {0};
    CWArgs cwargs = {.sort = RAM, .processes_count = 0};
    CWInfo cwinfo = {};

    uint16_t process_count = getProcesses(cwinfo, cwargs, processes, cwargs.processes_count);

    cr_assert_gt(process_count, 0);
    cr_assert_eq(processes[0].pid, 0);
}
