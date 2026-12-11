% ismember returns the last occurrence (Octave default)
[tf, loc] = ismember(2, [2 1 2]);
assert(tf && loc == 3);
[tf2, loc2] = ismember([1 2; 3 4], [3 4; 1 2; 3 4], 'rows');
assert(isequal(loc2, [2; 3]));
assert(isequal(tf2, [1; 1]));
disp('ok bughunt_lib_43')
