% C21: concatenating empty structs keeps the struct's field names.
s2 = struct("a", {1});
s2 = s2([]);
f = fieldnames([s2 s2]);
assert(isequal(f, {"a"}))
disp('ok bughunt_core_21')
