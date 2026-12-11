% factor is exact up to flintmax and errors above it
assert(isequal(factor(123456789), [3 3 3607 3803]));
ok = false; try; factor(1e20); catch; ok = true; end; assert(ok);
assert(factor(9007199254740881) == 9007199254740881);
assert(isequal(factor(12), [2 2 3]));
disp('ok bughunt_lib_38')
