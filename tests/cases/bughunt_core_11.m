% C11: warning("query", id) returns a struct; warning(struct) applies
% it; warning("query") returns a struct array of all known warnings.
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
assert(strcmp(s(1).identifier, "all"))
assert(strcmp(s(1).state, "on"))
found = false;
for i = 1:numel(s)
  if strcmp(s(i).identifier, "Octave:foo")
    assert(strcmp(s(i).state, "off"))
    found = true;
  end
end
assert(found)
warning("on", "Octave:foo");
s = warning("query", "Octave:foo");
assert(strcmp(s.state, "on"))
disp('ok bughunt_core_11')
