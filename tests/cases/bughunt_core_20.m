% C20 (guard): N-D broadcasting uses checked size products and stays correct.
a = zeros(2, 1, 3);
b = ones(1, 4, 1);
c = a + b;
assert(isequal(size(c), [2 4 3]))
assert(sum(c(:)) == 24)
disp('ok bughunt_core_20')
