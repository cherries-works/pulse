CC=gcc
LIBS=-lpthread -lz -lcurl
INCLUDES=-Iinclude

EXTRA_FLAGS_DEBUG = -fsanitize=address -fno-omit-frame-pointer

FLAGS=-Wall -Werror -Wextra -Wconversion -Wno-unused-parameter -O3
VERSION ?= $(shell git describe --tags --always 2>/dev/null || echo unknown)
COMMIT  := $(shell git rev-parse --short HEAD 2>/dev/null || echo unknown)

CFLAGS=$(INCLUDES) $(FLAGS) -DPULSE_VERSION=\"$(VERSION)\" -DPULSE_COMMIT=\"$(COMMIT)\"
LDFLAGS=$(LIBS)

progname = pulse
build = build
bin = dist
target = $(bin)/$(progname)

main = main.c
utils = src/utils/constants.c src/utils/file.c src/utils/terminal.c src/utils/strings.c src/utils/format.c src/utils/dir.c
commands = src/commands/config.c src/commands/handler.c src/commands/help.c src/commands/info.c src/commands/list.c src/commands/monitor.c src/commands/process.c src/commands/prune.c src/commands/remote.c src/commands/snapshot.c src/commands/stop.c src/commands/top.c src/commands/upgrade.c src/commands/version.c
parse = src/parse/cpu.c src/parse/disk.c src/parse/load.c src/parse/memory.c src/parse/network.c src/parse/process.c src/parse/system.c src/parse/uptime.c src/parse/info.c src/parse/temp.c src/parse/ip.c src/parse/container.c
http = src/http/server.c src/http/request.c src/http/routes.c src/http/auth.c
args = src/args/args.c
render = src/render/render.c src/render/utils.c src/render/start.c
daemon = src/daemon/start.c src/daemon/read.c src/daemon/write.c src/daemon/alerts.c src/daemon/history.c
log = src/log/end.c src/log/log.c
app = src/app/routes.c src/app/start.c
setup = src/setup/setup.c
config = src/config/toml.c
hub = src/hub/hub.c src/hub/append.c src/hub/remove.c src/hub/store.c

src = $(render) $(parse) $(utils) $(http) $(commands) $(setup) $(daemon) $(log) $(config) $(app) $(hub) $(args) $(main)

obj = $(src:%.c=$(build)/%.o)
dep = $(obj:.o=.d)

all: $(target)

test: $(target)
	$(MAKE) -C test/unit
	bash test/test_process_not_found.sh "$(CURDIR)/$(target)"

prefix ?= /usr
bindir ?= $(prefix)/bin
datadir ?= $(prefix)/share
bash_completion_dir ?= $(datadir)/bash-completion/completions
destdir ?=

install: $(target)
	install -Dm755 $(target) $(destdir)$(bindir)/$(progname)
	install -Dm644 contrib/completions/pulse.bash \
		$(destdir)$(bash_completion_dir)/pulse

debug: LDFLAGS += $(EXTRA_FLAGS_DEBUG)
debug: CFLAGS += $(EXTRA_FLAGS_DEBUG)
debug: $(target)

$(target): $(obj) | $(bin)
	$(CC) $(obj) -o $(target) $(LDFLAGS)

# any .c file, compile it into .o file in build folder
# $@ is the output file, like build/src/utils/file.o
#
# @ is to NOT print the command.
# $< (the .c file) | $@ (already mentioned) .o file.
$(build)/%.o: %.c | $(build)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

# to rebuild on header changes
-include $(dep)

$(build):
	mkdir -p $(build)

$(bin):
	mkdir -p $(bin)

clean:
	rm -rf $(build) $(bin)

.PHONY: all test clean
