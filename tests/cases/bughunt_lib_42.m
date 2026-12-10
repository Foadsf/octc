% C42: union ia/ib cover shared values; stable order honoured
[c, ia, ib] = union([1 2], [2 3]);
assert(isequal(c, [1 2 3]));
assert(isequal(ia, [1; 2]));
assert(isequal(ib, [1; 2]));
assert(isequal(union([3 1 2], [2 4], 'stable'), [3 1 2 4]));
assert(isequal(intersect([3 1 2], [2 4], 'stable'), 2));
assert(isequal(setdiff([3 1 2], [2 4], 'stable'), [3 1]));
disp('ok bughunt_lib_42')
