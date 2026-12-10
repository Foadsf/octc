% C45: diff along a dimension beyond the array keeps the input dims
assert(isequal(size(diff(ones(2, 3), 1, 3)), [2 3 0]));
assert(isequal(size(diff(ones(2, 3), 1, 4)), [2 3 1 0]));
assert(isequal(diff([1 2 3], 1, 2), [1 1]));
disp('ok bughunt_lib_45')
