% C41: sortrows sorts cellstr matrices row-wise, not flat
s = sortrows({'b', 'a'; 'd', 'c'});
assert(strcmp(s{1, 1}, 'b') && strcmp(s{1, 2}, 'a'));
assert(strcmp(s{2, 1}, 'd') && strcmp(s{2, 2}, 'c'));
[s2, ix] = sortrows({'d', 'c'; 'b', 'a'});
assert(strcmp(s2{1, 1}, 'b') && isequal(ix, [2; 1]));
disp('ok bughunt_lib_41')
