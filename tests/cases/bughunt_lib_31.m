% C31: linspace/logspace with n = 0 return empty
assert(isempty(linspace(1, 2, 0)));
assert(isequal(size(linspace(1, 2, 0)), [1 0]));
assert(isempty(logspace(0, 1, 0)));
assert(isequal(size(logspace(0, 1, 0)), [1 0]));
assert(isequal(linspace(1, 2, 3), [1 1.5 2]));
disp('ok bughunt_lib_31')
