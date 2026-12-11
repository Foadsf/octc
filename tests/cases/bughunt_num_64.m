assert(isequal(quantile([1 2 3 4], 0.5, 100), [1 2 3 4]));
assert(quantile([1 2 3 4], 0.5) == 2.5);
disp('ok bughunt_num_64');
