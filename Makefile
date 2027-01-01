PREFIX ?= $(HOME)/.local

.PHONY: build install test
build:
	blood build --release -o bloodmux

install: build
	@if test -S "$(HOME)/.local/share/bloodmux/session.sock" && ! cmp -s bloodmux "$(PREFIX)/bin/bloodmux"; then \
		echo "Bloodmux is running. Run :upgrade inside it to load the new build. Older servers need a restart."; \
	fi
	install -Dm755 bloodmux "$(PREFIX)/bin/bloodmux"
	ln -sfn bloodmux "$(PREFIX)/bin/bmux"
	mkdir -p "$(HOME)/.config/bloodmux"
	test -e "$(HOME)/.config/bloodmux/config" || install -m600 config.example "$(HOME)/.config/bloodmux/config"

test: build
	blood check
	blood lint
	blood test
	python3 tests/session.py
	python3 -B tests/git_agents.py
	python3 -B tests/workspaces.py
