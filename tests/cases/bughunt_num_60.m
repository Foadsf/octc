assert(full(sum(sparse([1 2; 3 4]), 'all')) == 10);
assert(full(sum(sparse([1 NaN]), 'omitnan')) == 1);
assert(isequal(full(sum(sparse([1 NaN; 3 4]), 1, 'omitnan')), [4 4]));
assert(isequal(full(sum(sparse([1 2; 3 4]), 2)), [3; 7]));
disp('ok bughunt_num_60');
