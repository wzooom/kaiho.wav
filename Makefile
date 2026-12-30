# make check-Pump   sound checks for one plugin (add -all for every plugin)
# make demos-Pump   off and on demo clips into out/demos/Pump
PLUGINS := $(notdir $(patsubst %/plugin.json,%,$(wildcard plugins/*/plugin.json)))
CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -Wno-unknown-warning-option -Wno-mismatched-new-delete -Icore -Itools
.PHONY: check-all check-% demos-%
check-all: $(PLUGINS:%=check-%)
check-%:
	@mkdir -p out/bin; echo "== $*"; $(CXX) $(CXXFLAGS) -Iplugins/$* tools/check.cpp -o out/bin/check-$* && out/bin/check-$*
demos-%:
	@python3 tools/demos.py $*
