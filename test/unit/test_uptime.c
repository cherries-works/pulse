#include <criterion/criterion.h>

#include "parse.h"

Test(uptime, parses_seconds_from_proc_uptime) {
    char buffer[] = "12345.67 890.12\n";

    cr_assert_eq(parseUptime(sizeof(buffer), buffer), 12345);
}

Test(uptime, parses_integer_without_a_fraction) {
    char buffer[] = "42";

    cr_assert_eq(parseUptime(sizeof(buffer), buffer), 42);
}

Test(uptime, handles_zero) {
    char buffer[] = "0.00 0.00\n";

    cr_assert_eq(parseUptime(sizeof(buffer), buffer), 0);
}

Test(uptime, handles_empty_input) {
    char buffer[] = "";

    cr_assert_eq(parseUptime(sizeof(buffer), buffer), 0);
}

Test(uptime, handles_malformed_input) {
    char buffer[] = "not-a-number 12.0\n";

    cr_assert_eq(parseUptime(sizeof(buffer), buffer), 0);
}

Test(uptime, stops_at_the_input_boundary) {
    char buffer[] = "987654.32 10.0\n";

    cr_assert_eq(parseUptime(5, buffer), 98765);
}

Test(uptime, parses_the_maximum_number_of_digits) {
    char buffer[] = "123456789012345 0.00\n";

    cr_assert_eq(parseUptime(sizeof(buffer), buffer), 123456789012345ULL);
}
