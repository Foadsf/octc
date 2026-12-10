m = merge([1 0], 'a', 'b');
assert(ischar(m));
assert(all(m == 'ab'));
n = merge([1 0], 1, 2);
assert(isnumeric(n));
assert(isequal(n, [1 2]));
disp('ok bughunt_str_merge');
