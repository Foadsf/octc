[L, n] = bwlabeln(ones(2, 2, 2, 2, 2, 2, 2));
assert(n == 1);
assert(isequal(size(L), [2 2 2 2 2 2 2]));
disp('ok bughunt_num_66');
