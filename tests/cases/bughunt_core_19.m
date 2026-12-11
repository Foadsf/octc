% C19: concatenation with char yields char in Octave, whatever the
% numeric class on the other side.
warning("off", "all");
assert(strcmp(class([1 'a']), "char"))
assert(isequal(double([1 'a']), [1 97]))
assert(strcmp(class(['a' 1]), "char"))
assert(strcmp(class([true 'a']), "char"))
assert(strcmp(class([single(1) 'a']), "char"))
assert(strcmp(class([int8(1) 'a']), "char"))
assert(isequal([true 1], [1 1]))
disp('ok bughunt_core_19')
