% C21: concatenating only empty structs drops the field names in
% Octave; concatenating an empty struct with a scalar keeps them.
s2 = struct("a", {1});
s2 = s2([]);
c = [s2 s2];
assert(isequal(size(c), [0 0]))
assert(isempty(fieldnames(c)))
s3 = struct("a", 1);
c = [s2 s3];
assert(isequal(fieldnames(c), {"a"}))
assert(c.a == 1)
disp('ok bughunt_core_21')
