% diff along a dimension beyond ndims errors in Octave
ok = false; try; diff(ones(2, 3), 1, 3); catch; ok = true; end; assert(ok);
ok = false; try; diff(ones(2, 3), 1, 4); catch; ok = true; end; assert(ok);
assert(isequal(diff([1 2 3], 1, 2), [1 1]));
assert(isequal(size(diff(ones(2, 3, 4), 1, 3)), [2 3 3]));
disp('ok bughunt_lib_45')
