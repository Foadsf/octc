% C38: factor is prompt and exact, including a prime near 2^53
assert(isequal(factor(123456789), [3 3 3607 3803]));
f = factor(1e20);
assert(numel(f) == 40 && sum(f == 2) == 20 && sum(f == 5) == 20);
assert(factor(9007199254740881) == 9007199254740881);
assert(isequal(factor(12), [2 2 3]));
disp('ok bughunt_lib_38')
