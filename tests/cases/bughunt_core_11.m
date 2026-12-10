% C11: warning("query") returns a struct; warning(struct) applies it.
warning("off", "all");
s = warning("query", "all");
assert(strcmp(s.state, "off"))
warning(struct("identifier", "all", "state", "on"));
s = warning("query", "all");
assert(strcmp(s.state, "on"))
warning("off", "Octave:foo");
s = warning("query", "Octave:foo");
assert(strcmp(s.identifier, "Octave:foo"))
assert(strcmp(s.state, "off"))
s = warning("query");
assert(strcmp(s.identifier, "all"))
assert(strcmp(s.state, "on"))
warning("on", "Octave:foo");
s = warning("query", "Octave:foo");
assert(strcmp(s.state, "on"))
disp('ok bughunt_core_11')
