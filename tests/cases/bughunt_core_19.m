% C19: concatenation promotes numeric over char; [1 'a'] is double [1 97].
assert(strcmp(class([1 'a']), "double"))
assert(isequal([1 'a'], [1 97]))
assert(strcmp(class(['a' 1]), "double"))
assert(strcmp(class([true 'a']), "char"))
assert(strcmp(class([single(1) 'a']), "single"))
assert(strcmp(class([int8(1) 'a']), "int8"))
assert(isequal([true 1], [1 1]))
disp('ok bughunt_core_19')
