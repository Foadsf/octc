s_all = sum(sparse([1 2; 3 4]), 'all');
assert(issparse(s_all));
assert(full(s_all) == 10);
assert(full(sum(sparse([1 NaN]), 'omitnan')) == 1);
assert(isequal(full(sum(sparse([1 NaN; 3 4]), 1, 'omitnan')), [4 4]));
assert(isequal(full(sum(sparse([1 2; 3 4]), 2)), [3; 7]));
assert(isequal(full(sum(sparse([1 2; 3 4]))), [4 6]));
disp('ok bughunt_num_60');
