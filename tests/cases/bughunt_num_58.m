S = sparse(ones(2, 2));
S(5) = 9;
assert(isequal(size(S), [2 3]));
assert(full(S(1, 3)) == 9);
assert(isequal(full(S), [1 1 9; 1 1 0]));
disp('ok bughunt_num_58');
