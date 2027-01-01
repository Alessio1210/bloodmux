PREFIX ?= $(HOME)/.local

.PHONY: build install test
build:
	blood build --release -o bloodmux

install: build
	install -Dm755 bloodmux "$(PREFIX)/bin/bloodmux"
	ln -sfn bloodmux "$(PREFIX)/bin/bmux"
	mkdir -p "$(HOME)/.config/bloodmux"
	test -e "$(HOME)/.config/bloodmux/config" || install -m600 config.example "$(HOME)/.config/bloodmux/config"

test: build
	blood check
	blood lint
	blood test
	python3 tests/session.py
