# make check-Dotto   sound and ear-safety checks for one plugin
# make check-all    the same, for every plugin
# make demos-Dotto   off and on demo clips into out/demos/Dotto
# make web          browser builds of every plugin into out/web (needs WASI_SDK)
PLUGINS := $(notdir $(patsubst %/plugin.json,%,$(wildcard plugins/*/plugin.json)))

CXXFLAGS := -std=c++17 -O2 -Wall -Wextra
CXXFLAGS += -Wno-unknown-warning-option -Wno-mismatched-new-delete
CXXFLAGS += -Icore -Itools

.PHONY: web check-all check-% demos-%

check-all: $(PLUGINS:%=check-%)

check-%:
	@mkdir -p out/bin
	@echo "== $*"
	@$(CXX) $(CXXFLAGS) -Iplugins/$* tools/check.cpp -o out/bin/check-$*
	@out/bin/check-$*

web:
	@python3 tools/web.py

demos-%:
	@python3 tools/demos.py $*
