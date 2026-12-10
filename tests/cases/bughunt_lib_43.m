% C43: ismember returns the first occurrence
[tf, loc] = ismember(2, [2 1 2]);
assert(tf && loc == 1);
[tf2, loc2] = ismember([1 2; 3 4], [3 4; 1 2; 3 4], 'rows');
assert(isequal(loc2, [2; 1]));
assert(isequal(tf2, [1; 1]));
disp('ok bughunt_lib_43')
